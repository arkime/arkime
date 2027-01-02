/******************************************************************************/
/* python.c  -- Python integration for Arkime
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkimeconfig.h"

#ifndef HAVE_PYTHON
void arkime_python_init() {}
void arkime_python_exit() {}
#else
#include "arkime.h"
#define PY_SSIZE_T_CLEAN
#include "Python.h"
#include <arpa/inet.h>
#include <sys/socket.h>

// PyThreadState_GetUnchecked was made public in 3.13; 3.12 only has the private name
#if PY_VERSION_HEX < 0x030D0000
#define PyThreadState_GetUnchecked _PyThreadState_UncheckedGet
#endif

extern ArkimeConfig_t        config;

typedef struct ArkimePyCbMap {
    PyObject *cb[MAX_INTERFACES * MAX_THREADS_PER_INTERFACE];
    gboolean  isPacket;
    gboolean  isSave;      // A save callback, not a pre_save one
} ArkimePyCbMap_t;

GHashTable *arkimePyCbMap = NULL;

LOCAL ARKIME_LOCK_DEFINE(singleLock);

LOCAL PyThreadState *mainThreadState;
LOCAL PyThreadState *packetThreadState[ARKIME_MAX_PACKET_THREADS];
LOCAL PyThreadState *readerThreadState[MAX_INTERFACES * MAX_THREADS_PER_INTERFACE];

LOCAL gboolean disablePython;
LOCAL GPtrArray *filesLoaded;
/******************************************************************************/
typedef struct {
    int dummy;
} ArkimeState;

extern __thread int arkimePacketThread;
LOCAL __thread int arkimeReaderThread = -1;
LOCAL int loadingThread = -1;
LOCAL __thread gboolean readerLoading;
LOCAL __thread ArkimeSession_t *finalSaveSession; // The session the final save callbacks are running for

// How many callbacks each interpreter has registered while loading, [0] reader and [1] packet threads
LOCAL int cbSeq[2][MAX_INTERFACES * MAX_THREADS_PER_INTERFACE];

/******************************************************************************/
// Convert an opaque Python integer handle (created with PyLong_FromVoidPtr) back
// into a C pointer. PyLong_AsVoidPtr returns NULL and sets an exception when the
// argument isn't a valid integer; without this guard a wrong Python argument
// would be used as an invalid pointer. Sets a ValueError if the handle is NULL
// without an exception already set (e.g. a literal 0), then returns NULL so the
// exception propagates back to Python.
#define ARKIME_PY_HANDLE(var, type, obj) \
    type *var = (type *)PyLong_AsVoidPtr(obj); \
    if (var == NULL) { \
        if (!PyErr_Occurred()) \
            PyErr_SetString(PyExc_ValueError, "Invalid Arkime handle"); \
        return NULL; \
    }

// For callers that have something to free before they return NULL
LOCAL ArkimeSession_t *arkime_python_session_handle(PyObject *obj)
{
    ARKIME_PY_HANDLE(session, ArkimeSession_t, obj);
    return session;
}
/******************************************************************************/
LOCAL void arkime_python_cb_map_free(gpointer data)
{
    ARKIME_TYPE_FREE(ArkimePyCbMap_t, data);
}
/******************************************************************************/
LOCAL void arkime_python_release_callbacks_for_thread(int thread, gboolean isPacket)
{
    ARKIME_LOCK(singleLock);
    GHashTableIter iter;
    gpointer key, value;
    g_hash_table_iter_init(&iter, arkimePyCbMap);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        ArkimePyCbMap_t *map = (ArkimePyCbMap_t *)value;
        if (map->cb[thread] != NULL && map->isPacket == isPacket) {
            Py_DECREF(map->cb[thread]);
            map->cb[thread] = NULL;
        }
    }
    ARKIME_UNLOCK(singleLock);
}
/******************************************************************************/
// True while this thread is running the top level of the scripts
LOCAL gboolean arkime_python_loading()
{
    return arkimeReaderThread >= 0 ? readerLoading : arkimePacketThread < 0;
}
/******************************************************************************/
// Run a script as a module of its own, arkime_script_<file name>. PyRun_SimpleFile runs every file
// in the one __main__ of the interpreter, where the globals of the script loaded last replaced the
// ones the callbacks of the earlier scripts use. Being in sys.modules lets pickle and typing find
// what a script defines, and a later script can import an earlier one by that name.
LOCAL gboolean arkime_python_run_file(FILE *fp, const char *file)
{
    // The file name up to its first ., with what a module name can't have changed to _
    char *base = g_path_get_basename(file);
    char *dot = strchr(base, '.');
    if (dot)
        *dot = 0;
    GString *name = g_string_new("arkime_script_");
    for (const char *c = base; *c; c++)
        g_string_append_c(name, g_ascii_isalnum(*c) ? *c : '_');
    g_free(base);

    // Files with the same name in different directories each get a module
    PyObject *modules = PyImport_GetModuleDict(); // borrowed
    const gsize nameLen = name->len;
    for (int i = 2; PyDict_GetItemString(modules, name->str); i++) {
        g_string_truncate(name, nameLen);
        g_string_append_printf(name, "_%d", i);
    }

    PyObject *module = PyModule_New(name->str);
    PyObject *path = PyUnicode_DecodeFSDefault(file);
    PyObject *globals = module ? PyModule_GetDict(module) : NULL; // borrowed
    if (!globals || !path ||
        PyDict_SetItemString(globals, "__file__", path) < 0 ||
        PyDict_SetItemString(globals, "__builtins__", PyEval_GetBuiltins()) < 0 ||
        PyDict_SetItemString(modules, name->str, module) < 0) {
        Py_XDECREF(module);
        Py_XDECREF(path);
        g_string_free(name, TRUE);
        fclose(fp);
        return FALSE;
    }
    Py_DECREF(path);

    // sys.modules and the functions the script defined keep the globals alive
    PyObject *result = PyRun_FileExFlags(fp, file, Py_file_input, globals, globals, 1, NULL);
    Py_DECREF(module);
    if (!result) {
        // Like a failed import, keep the error for the caller to print
        PyObject *exc = PyErr_GetRaisedException();
        if (PyDict_DelItemString(modules, name->str) < 0)
            PyErr_Clear();
        PyErr_SetRaisedException(exc);
        g_string_free(name, TRUE);
        return FALSE;
    }
    Py_DECREF(result);
    g_string_free(name, TRUE);
    return TRUE;
}
/******************************************************************************/
/**
 * Need to save the py callback per thread. The key is the order of the register calls while
 * the scripts load, and the register name + the callback name after that.
 */
LOCAL ArkimePyCbMap_t *arkime_python_save_callback(const char *name, PyObject *py_callback_obj, gboolean isPacket)
{
    char key[100];

    // Every interpreter runs the same scripts, so while they load the same register call
    // is made in the same order in each of them. That order is the key, so one function
    // can be registered more than once: for tcp and udp, for several matches or ports.
    if (arkime_python_loading()) {
        const int thread = arkimeReaderThread >= 0 ? arkimeReaderThread : loadingThread;
        snprintf(key, sizeof(key), "%c%d", isPacket ? 'p' : 'r', cbSeq[isPacket ? 1 : 0][thread]++);
    } else {
        // Registered later from a callback, all there is to go on is the names
        PyObject *name_obj = PyObject_GetAttrString(py_callback_obj, "__name__");
        if (name_obj != NULL) {
            const char *pyname = PyUnicode_AsUTF8(name_obj);
            snprintf(key, sizeof(key), "%s:%s", name, pyname);
        } else {
            // Not every callable has a name, a functools.partial doesn't
            PyErr_Clear();
            g_strlcpy(key, name, sizeof(key));
        }
        Py_XDECREF(name_obj);
    }

    ARKIME_LOCK(singleLock);
    ArkimePyCbMap_t *map = g_hash_table_lookup(arkimePyCbMap, key);
    int isNew = map == NULL;

    if (!map) {
        map = ARKIME_TYPE_ALLOC0(ArkimePyCbMap_t);
        map->isPacket = isPacket;
        g_hash_table_insert(arkimePyCbMap, g_strdup(key), map);
    }
    ARKIME_UNLOCK(singleLock);

    // Support registering callbacks in the main thread, packet threads, and reader threads.
    if (arkimeReaderThread >= 0) {
        map->cb[arkimeReaderThread] = py_callback_obj;
    } else if (arkimePacketThread >= 0) {
        map->cb[arkimePacketThread] = py_callback_obj;
    } else {
        map->cb[loadingThread] = py_callback_obj;
    }
    if (isNew)
        return map;
    return NULL;
}

/******************************************************************************/
/**
 * Every register call gets its own map, which the classifiers use as uw. So the same function
 * registered twice for the same classifier would look like two classifiers and run twice. A
 * function's first map is its uw for every classifier, which lets the second be found a duplicate.
 * The functions are looked up in a dict of the interpreter that is registering, so ones that are
 * equal are the same function: obj.method is a new object every time it is written.
 */
LOCAL ArkimePyCbMap_t *arkime_python_classify_uw(ArkimePyCbMap_t *map, PyObject *py_callback_obj)
{
    if (!map)
        return NULL;

    PyObject *idict = PyInterpreterState_GetDict(PyInterpreterState_Get()); // borrowed
    if (!idict)
        return map;

    PyObject *firstMaps = PyDict_GetItemString(idict, "arkime_classify_uw"); // borrowed
    if (!firstMaps) {
        firstMaps = PyDict_New();
        if (!firstMaps || PyDict_SetItemString(idict, "arkime_classify_uw", firstMaps) < 0) {
            Py_XDECREF(firstMaps);
            PyErr_Clear();
            return map;
        }
        Py_DECREF(firstMaps); // idict has it now
    }

    PyObject *first = PyDict_GetItemWithError(firstMaps, py_callback_obj); // borrowed
    if (first)
        return PyLong_AsVoidPtr(first);

    // Something that can't be hashed is never a duplicate
    if (PyErr_Occurred()) {
        PyErr_Clear();
        return map;
    }

    PyObject *value = PyLong_FromVoidPtr(map);
    if (!value || PyDict_SetItem(firstMaps, py_callback_obj, value) < 0)
        PyErr_Clear();
    Py_XDECREF(value);
    return map;
}

/******************************************************************************/
/**
 * The classifiers keep the name and match they are given for good, and both point into Python
 * objects that can be freed. One copy of each is kept, so what was copied for a registration
 * that is dropped as a duplicate isn't leaked.
 */
LOCAL const void *arkime_python_keep(const void *data, size_t len)
{
    static GHashTable *kept;

    if (len == 0)
        return NULL;

    GBytes *bytes = g_bytes_new(data, len);

    ARKIME_LOCK(singleLock);
    if (!kept)
        kept = g_hash_table_new(g_bytes_hash, g_bytes_equal);
    GBytes *found = g_hash_table_lookup(kept, bytes);
    if (found) {
        g_bytes_unref(bytes);
        bytes = found;
    } else {
        g_hash_table_add(kept, bytes);
    }
    ARKIME_UNLOCK(singleLock);
    return g_bytes_get_data(bytes, NULL);
}

///////////////////////////////////////////////////////////////////////////////
// Arkime
///////////////////////////////////////////////////////////////////////////////
/******************************************************************************/
// What a parser callback returned as an int. One that doesn't fit is all consumed, and the
// OverflowError can't be left set for the next call into python to trip over.
LOCAL int arkime_python_result_int(PyObject *result)
{
    const long value = PyLong_AsLong(result);
    if (value == -1 && PyErr_Occurred()) {
        PyErr_Clear();
        return 0;
    }
    if (value > INT_MAX || value < INT_MIN)
        return 0;
    return value;
}
/******************************************************************************/
// Strings from capture are bytes off the wire, and a long one is cut at a byte count, so they
// aren't always utf-8. PyUnicode_FromString fails on those and the callback died with a SystemError.
LOCAL PyObject *arkime_python_str(const char *str)
{
    return PyUnicode_DecodeUTF8(str, strlen(str), "replace");
}
/******************************************************************************/
// The memory a view is of is only good during the callback. A script that kept the view gets a
// ValueError when it reads it later instead of what is in that memory by then.
LOCAL void arkime_python_view_done(PyObject *view)
{
    if (!view || !PyMemoryView_Check(view))
        return;

#ifdef _Py_MANAGED_BUFFER_RELEASED
    // Every view of the memory, so the slices too, shares this. Python does the same when the
    // last view goes, and there is nothing to release for memory from PyMemoryView_FromMemory.
    _PyManagedBufferObject *mbuf = ((PyMemoryViewObject *)view)->mbuf;
    if (!(mbuf->flags & _Py_MANAGED_BUFFER_RELEASED)) {
        mbuf->flags |= _Py_MANAGED_BUFFER_RELEASED;
        PyObject_GC_UnTrack(mbuf);
    }
#else
    // Only stops this view, a slice the script kept is a view of its own
    PyObject *result = PyObject_CallMethod(view, "release", NULL);
    if (result)
        Py_DECREF(result);
    else
        PyErr_Clear();
#endif
}
/******************************************************************************/
LOCAL void arkime_python_classify_cb(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *uw)
{
    // Only registered in some interpreters, like one whose script stopped loading early
    ArkimePyCbMap_t *map = (ArkimePyCbMap_t *)uw;
    PyObject *py_callback_obj = map->cb[arkimePacketThread];
    if (!py_callback_obj)
        return;

    PyEval_RestoreThread(packetThreadState[arkimePacketThread]);
    PyObject *py_packet_memview = PyMemoryView_FromMemory((char *)data, len, PyBUF_READ);
    PyObject *py_session_opaque_ptr = PyLong_FromVoidPtr(session);

    PyObject *py_args = Py_BuildValue("(OOii)", py_session_opaque_ptr, py_packet_memview, len, which);

    if (!py_args) {
        PyErr_Print();
        LOGEXIT("Error building arguments tuple for Python callback");
    }

    PyObject *result = PyObject_CallObject(py_callback_obj, py_args);
    if (result == NULL) {
        PyErr_Print(); // Print any unhandled Python exceptions from the callback
        LOG("Error calling Python callback function from C");
    } else {
        Py_DECREF(result); // Decrement reference count of the Python result object
    }

    arkime_python_view_done(py_packet_memview);
    Py_XDECREF(py_packet_memview);
    Py_XDECREF(py_args);
    Py_XDECREF(py_session_opaque_ptr);

    PyEval_SaveThread();
}
/******************************************************************************/
LOCAL PyObject *arkime_python_register_tcp_classifier(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    if (arkimePacketThread == -1 && loadingThread == -1) {
        Py_RETURN_NONE;
    }

    const char *name_str;
    int offset;
    PyObject *py_match_bytes_obj;
    PyObject *py_callback_obj;

    const uint8_t *match_bytes = NULL;
    Py_ssize_t match_len = 0;

    // s: name (Python string -> C char*)
    // i: offset (Python int -> C int)
    // S: py_match_bytes_obj (Python bytes object -> C PyObject*)
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "siSO", &name_str, &offset, &py_match_bytes_obj, &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (PyBytes_AsStringAndSize(py_match_bytes_obj, (char **)&match_bytes, &match_len) == -1) {
        return NULL;
    }

    // The classifier looks at data + offset, so it has to be inside a packet
    if (offset < 0 || offset > ARKIME_PACKET_MAX_LEN || match_len > ARKIME_PACKET_MAX_LEN) {
        PyErr_SetString(PyExc_ValueError, "offset and the match length must be from 0 to 65535");
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }
    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(name_str, py_callback_obj, TRUE);
    map = arkime_python_classify_uw(map, py_callback_obj);

    if (map) {
        // Copy name/match: the classifier stores the pointers permanently but
        // they point into Python object internals that may be freed
        arkime_parsers_classifier_register_tcp(
            arkime_python_keep(name_str, strlen(name_str) + 1),
            map,
            offset,
            arkime_python_keep(match_bytes, match_len),
            (int)match_len,
            arkime_python_classify_cb
        );
    }

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_register_udp_classifier(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    if (arkimePacketThread == -1 && loadingThread == -1) {
        Py_RETURN_NONE;
    }

    const char *name_str;
    int offset;
    PyObject *py_match_bytes_obj;
    PyObject *py_callback_obj;

    const uint8_t *match_bytes = NULL;
    Py_ssize_t match_len = 0;

    // s: name (Python string -> C char*)
    // i: offset (Python int -> C int)
    // S: py_match_bytes_obj (Python bytes object -> C PyObject*)
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "siSO", &name_str, &offset, &py_match_bytes_obj, &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (PyBytes_AsStringAndSize(py_match_bytes_obj, (char **)&match_bytes, &match_len) == -1) {
        return NULL;
    }

    // The classifier looks at data + offset, so it has to be inside a packet
    if (offset < 0 || offset > ARKIME_PACKET_MAX_LEN || match_len > ARKIME_PACKET_MAX_LEN) {
        PyErr_SetString(PyExc_ValueError, "offset and the match length must be from 0 to 65535");
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }
    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(name_str, py_callback_obj, TRUE);
    map = arkime_python_classify_uw(map, py_callback_obj);

    if (map)
        arkime_parsers_classifier_register_udp(
            arkime_python_keep(name_str, strlen(name_str) + 1),
            map,
            offset,
            arkime_python_keep(match_bytes, match_len),
            (int)match_len,
            arkime_python_classify_cb
        );

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_register_sctp_classifier(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    if (arkimePacketThread == -1 && loadingThread == -1) {
        Py_RETURN_NONE;
    }

    const char *name_str;
    int offset;
    PyObject *py_match_bytes_obj;
    PyObject *py_callback_obj;

    const uint8_t *match_bytes = NULL;
    Py_ssize_t match_len = 0;

    // s: name (Python string -> C char*)
    // i: offset (Python int -> C int)
    // S: py_match_bytes_obj (Python bytes object -> C PyObject*)
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "siSO", &name_str, &offset, &py_match_bytes_obj, &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (PyBytes_AsStringAndSize(py_match_bytes_obj, (char **)&match_bytes, &match_len) == -1) {
        return NULL;
    }

    // The classifier looks at data + offset, so it has to be inside a packet
    if (offset < 0 || offset > ARKIME_PACKET_MAX_LEN || match_len > ARKIME_PACKET_MAX_LEN) {
        PyErr_SetString(PyExc_ValueError, "offset and the match length must be from 0 to 65535");
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }
    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(name_str, py_callback_obj, TRUE);
    map = arkime_python_classify_uw(map, py_callback_obj);

    if (map)
        arkime_parsers_classifier_register_sctp(
            arkime_python_keep(name_str, strlen(name_str) + 1),
            map,
            offset,
            arkime_python_keep(match_bytes, match_len),
            (int)match_len,
            arkime_python_classify_cb
        );

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_register_sctp_protocol_classifier(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    if (arkimePacketThread == -1 && loadingThread == -1) {
        Py_RETURN_NONE;
    }

    const char *name_str;
    int protocol;
    PyObject *py_callback_obj;

    // s: name (Python string -> C char*)
    // i: protocol (Python int -> C int)
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "siO", &name_str, &protocol, &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }

    if (protocol < 0 || protocol > 255) {
        PyErr_SetString(PyExc_ValueError, "protocol must be 0-255");
        return NULL;
    }

    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(name_str, py_callback_obj, TRUE);
    map = arkime_python_classify_uw(map, py_callback_obj);

    // Copy name: the classifier stores the pointer permanently but it points
    // into Python object internals that may be freed
    if (map)
        arkime_parsers_classifier_register_sctp_protocol(
            arkime_python_keep(name_str, strlen(name_str) + 1),
            map,
            protocol,
            arkime_python_classify_cb
        );

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_register_port_classifier(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    if (arkimePacketThread == -1 && loadingThread == -1) {
        Py_RETURN_NONE;
    }

    const char *name_str;
    int port;
    int type;
    PyObject *py_callback_obj;

    // s: name
    // i: port
    // i: type
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "siiO", &name_str, &port, &type, &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }

    if (port < 0 || port > 65535) {
        PyErr_SetString(PyExc_ValueError, "port must be 0-65535");
        return NULL;
    }

    if (type <= 0 || type > (ARKIME_PARSERS_PORT_UDP | ARKIME_PARSERS_PORT_TCP | ARKIME_PARSERS_PORT_SCTP)) {
        PyErr_SetString(PyExc_ValueError, "kind must be made of the arkime.PORT_ constants");
        return NULL;
    }

    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(name_str, py_callback_obj, TRUE);
    map = arkime_python_classify_uw(map, py_callback_obj);

    if (map)
        arkime_parsers_classifier_register_port(
            arkime_python_keep(name_str, strlen(name_str) + 1),
            map,
            port,
            type,
            arkime_python_classify_cb
        );

    Py_RETURN_NONE;
}

/******************************************************************************/
// Both presave/save use same callback
LOCAL uint32_t arkime_python_session_save_cb(ArkimeSession_t *session, const uint8_t UNUSED(*data), int len, void UNUSED(*uw), void *cbuw)
{
    // Only registered in some interpreters, like one whose script stopped loading early
    ArkimePyCbMap_t *map = cbuw;
    PyObject *py_callback_obj = map->cb[arkimePacketThread];
    if (!py_callback_obj)
        return 0;

    // A session is saved from inside a callback when arkime_session.decref
    // finishes the last outstanding request, which already has the thread state
    const gboolean nested = PyThreadState_GetUnchecked() != NULL;
    if (!nested)
        PyEval_RestoreThread(packetThreadState[arkimePacketThread]);

    PyObject *py_session_opaque_ptr = PyLong_FromVoidPtr(session);

    // len is final. After the final save callbacks the session is freed, so incref is refused.
    ArkimeSession_t *const wasFinalSave = finalSaveSession;
    if (map->isSave && len)
        finalSaveSession = session;

    PyObject *py_args = Py_BuildValue("(Oi)", py_session_opaque_ptr, len);

    if (!py_args) {
        PyErr_Print();
        LOGEXIT("Error building arguments tuple for Python callback");
    }

    PyObject *result = PyObject_CallObject(py_callback_obj, py_args);
    if (result == NULL) {
        PyErr_Print(); // Print any unhandled Python exceptions from the callback
        LOG("Error calling Python callback function from C");
    } else {
        Py_DECREF(result); // Decrement reference count of the Python result object
    }

    finalSaveSession = wasFinalSave;

    Py_XDECREF(py_args);
    Py_XDECREF(py_session_opaque_ptr);

    if (!nested)
        PyEval_SaveThread();
    return 0;
}

/******************************************************************************/
LOCAL PyObject *arkime_python_register_save(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    if (arkimePacketThread == -1 && loadingThread == -1) {
        Py_RETURN_NONE;
    }

    PyObject *py_callback_obj;

    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "O", &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }
    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(":save", py_callback_obj, TRUE);
    if (map)
        map->isSave = 1;

    if (map)
        arkime_parsers_add_named_func2("arkime_session_save", arkime_python_session_save_cb, map);
    Py_RETURN_NONE;
}

/******************************************************************************/
LOCAL PyObject *arkime_python_register_pre_save(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    if (arkimePacketThread == -1 && loadingThread == -1) {
        Py_RETURN_NONE;
    }

    PyObject *py_callback_obj;

    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "O", &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }
    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(":pre_save", py_callback_obj, TRUE);

    if (map)
        arkime_parsers_add_named_func2("arkime_session_pre_save", arkime_python_session_save_cb, map);
    Py_RETURN_NONE;
}

/******************************************************************************/
LOCAL PyObject *arkime_python_field_define(PyObject UNUSED(*self), PyObject *args)
{
    const char *field;
    const char *def;

    // s: field
    // s: def
    if (!PyArg_ParseTuple(args, "ss", &field, &def)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (arkimePacketThread != -1) {
        PyErr_SetString(PyExc_RuntimeError, "arkime.field_define() can only be called at start up.");
        return NULL;
    }
    if (loadingThread != 0) {
        // -1 like the first interpreter got when the definition was bad, arkime_field_by_exp would exit
        return PyLong_FromLong(arkime_field_by_exp_ignore_error(field));
    }
    return PyLong_FromLong(arkime_field_define_text_full((char *)field, def, NULL));
}
/******************************************************************************/
LOCAL PyObject *arkime_python_field_get(PyObject UNUSED(*self), PyObject *args)
{
    const char *field;

    // s: field
    if (!PyArg_ParseTuple(args, "s", &field)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    // A field that doesn't exist is -1, not a reason to exit
    return PyLong_FromLong(arkime_field_by_exp_ignore_error(field));
}
/******************************************************************************/
LOCAL PyObject *arkime_python_config(PyObject UNUSED(*self), PyObject *args)
{
    const char *key;
    PyObject   *py_default = Py_None;

    // s: config key
    // O: optional value to return when the key isn't set
    if (!PyArg_ParseTuple(args, "s|O", &key, &py_default)) {
        return NULL;
    }

    char *value = arkime_config_str(NULL, key, NULL);
    if (!value) {
        return Py_NewRef(py_default);
    }

    PyObject *py_value = arkime_python_str(value);
    g_free(value);
    return py_value;
}
///////////////////////////////////////////////////////////////////////////////
// Arkime HTTP parser callbacks
///////////////////////////////////////////////////////////////////////////////
enum {
    ARKIME_PY_HTTP_MESSAGE_BEGIN,
    ARKIME_PY_HTTP_URL,
    ARKIME_PY_HTTP_HEADER_FIELD,
    ARKIME_PY_HTTP_HEADER_FIELD_RAW,
    ARKIME_PY_HTTP_HEADER_VALUE,
    ARKIME_PY_HTTP_HEADERS_COMPLETE,
    ARKIME_PY_HTTP_BODY,
    ARKIME_PY_HTTP_MESSAGE_COMPLETE,
    ARKIME_PY_HTTP_MAX
};

#define ARKIME_PY_HTTP_MAX_CBS 32

// Per session state, stored in the python plugin data slot of the session
typedef struct {
    uint32_t httpOff[ARKIME_PY_HTTP_MAX];  // Bit per callback that is turned off for the session
    uint8_t  doneMessageBegin[2];          // 0 for request, 1 for response
} ArkimePySession_t;

LOCAL int              pythonPluginIndex = -1;
LOCAL ArkimePyCbMap_t *httpCbs[ARKIME_PY_HTTP_MAX][ARKIME_PY_HTTP_MAX_CBS];
LOCAL int              httpCbsCnt[ARKIME_PY_HTTP_MAX];
LOCAL int              httpCbsLoaded[ARKIME_MAX_PACKET_THREADS][ARKIME_PY_HTTP_MAX]; // registered by each interpreter

/******************************************************************************/
LOCAL ArkimePySession_t *arkime_python_session_data(ArkimeSession_t *session, gboolean create)
{
    if (!session->pluginData)
        return NULL;

    ArkimePySession_t *ps = session->pluginData[pythonPluginIndex];
    if (!ps && create)
        ps = session->pluginData[pythonPluginIndex] = ARKIME_TYPE_ALLOC0(ArkimePySession_t);
    return ps;
}
/******************************************************************************/
LOCAL void arkime_python_http_cb(int type, ArkimeSession_t *session, const http_parser *hp, const char *at, size_t length)
{
    const int cnt = httpCbsCnt[type];
    if (cnt == 0 || arkimePacketThread < 0 || !packetThreadState[arkimePacketThread])
        return;

    ArkimePySession_t *ps = arkime_python_session_data(session, FALSE);

    const gboolean nested = PyThreadState_GetUnchecked() != NULL;
    if (!nested)
        PyEval_RestoreThread(packetThreadState[arkimePacketThread]);

    PyObject *py_session_opaque_ptr = PyLong_FromVoidPtr(session);
    PyObject *py_data;
    if (at) {
        py_data = PyMemoryView_FromMemory((char *)at, length, PyBUF_READ);
    } else {
        py_data = Py_None;
        Py_INCREF(py_data);
    }

    for (int i = 0; i < cnt; i++) {
        if (ps && (ps->httpOff[type] & (1U << i)))
            continue;

        PyObject *py_callback_obj = httpCbs[type][i]->cb[arkimePacketThread];
        if (!py_callback_obj)
            continue;

        // On error turn the callback off for this session
        long num = -1;
        PyObject *result = PyObject_CallFunction(py_callback_obj, "OOi", py_session_opaque_ptr, py_data, hp->type == HTTP_REQUEST ? 0 : 1);
        if (result == NULL) {
            PyErr_Print(); // Print any unhandled Python exceptions from the callback
            LOG("Error calling Python http callback function from C, skipping for session");
        } else {
            num = 0;
            if (PyLong_Check(result)) {
                num = PyLong_AsLong(result);
                if (num == -1 && PyErr_Occurred()) {
                    PyErr_Clear();
                    num = 0;
                }
            }
            Py_DECREF(result);
        }

        if (num == -1) {
            if (!ps)
                ps = arkime_python_session_data(session, TRUE);
            if (ps)
                ps->httpOff[type] |= (1U << i);
        }
    }

    arkime_python_view_done(py_data);
    Py_XDECREF(py_data);
    Py_XDECREF(py_session_opaque_ptr);

    if (!nested)
        PyEval_SaveThread();
}
/******************************************************************************/
// The http parser reports the start of a message before it knows the method, so
// MESSAGE_BEGIN is sent with the first callback of each message instead.
LOCAL void arkime_python_http_message_begin(ArkimeSession_t *session, const http_parser *hp)
{
    if (httpCbsCnt[ARKIME_PY_HTTP_MESSAGE_BEGIN] == 0)
        return;

    ArkimePySession_t *ps = arkime_python_session_data(session, TRUE);
    const int which = hp->type == HTTP_REQUEST ? 0 : 1;
    if (!ps || ps->doneMessageBegin[which])
        return;
    ps->doneMessageBegin[which] = 1;

    if (which == 0) {
        const char *method = http_method_str(hp->method);
        arkime_python_http_cb(ARKIME_PY_HTTP_MESSAGE_BEGIN, session, hp, method, strlen(method));
    } else {
        arkime_python_http_cb(ARKIME_PY_HTTP_MESSAGE_BEGIN, session, hp, NULL, 0);
    }
}
/******************************************************************************/
LOCAL void arkime_python_http_on_url(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    arkime_python_http_message_begin(session, hp);
    arkime_python_http_cb(ARKIME_PY_HTTP_URL, session, hp, at, length);
}
/******************************************************************************/
LOCAL void arkime_python_http_on_header_field(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    arkime_python_http_message_begin(session, hp);
    arkime_python_http_cb(ARKIME_PY_HTTP_HEADER_FIELD, session, hp, at, length);
}
/******************************************************************************/
LOCAL void arkime_python_http_on_header_field_raw(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    arkime_python_http_message_begin(session, hp);
    arkime_python_http_cb(ARKIME_PY_HTTP_HEADER_FIELD_RAW, session, hp, at, length);
}
/******************************************************************************/
LOCAL void arkime_python_http_on_header_value(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    arkime_python_http_cb(ARKIME_PY_HTTP_HEADER_VALUE, session, hp, at, length);
}
/******************************************************************************/
LOCAL void arkime_python_http_on_headers_complete(ArkimeSession_t *session, http_parser *hp)
{
    arkime_python_http_message_begin(session, hp);
    arkime_python_http_cb(ARKIME_PY_HTTP_HEADERS_COMPLETE, session, hp, NULL, 0);
}
/******************************************************************************/
LOCAL void arkime_python_http_on_body(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    arkime_python_http_cb(ARKIME_PY_HTTP_BODY, session, hp, at, length);
}
/******************************************************************************/
LOCAL void arkime_python_http_on_message_complete(ArkimeSession_t *session, http_parser *hp)
{
    arkime_python_http_message_begin(session, hp);
    arkime_python_http_cb(ARKIME_PY_HTTP_MESSAGE_COMPLETE, session, hp, NULL, 0);

    // Allow MESSAGE_BEGIN to fire again for the next message (keep-alive)
    ArkimePySession_t *ps = arkime_python_session_data(session, FALSE);
    if (ps)
        ps->doneMessageBegin[hp->type == HTTP_REQUEST ? 0 : 1] = 0;
}
/******************************************************************************/
LOCAL void arkime_python_plugin_save(ArkimeSession_t *session, int final)
{
    if (!final || !session->pluginData)
        return;

    ArkimePySession_t *ps = session->pluginData[pythonPluginIndex];
    if (ps) {
        ARKIME_TYPE_FREE(ArkimePySession_t, ps);
        session->pluginData[pythonPluginIndex] = NULL;
    }
}
/******************************************************************************/
// Only hook the http parser when a script asks for http callbacks
LOCAL void arkime_python_http_register_all()
{
    if (pythonPluginIndex != -1)
        return;

    pythonPluginIndex = arkime_plugins_register("python", TRUE);

    arkime_plugins_set_cb("python",
                          NULL,
                          NULL,
                          NULL,
                          NULL,
                          arkime_python_plugin_save,
                          NULL,
                          NULL,
                          NULL);

    arkime_plugins_set_http_ext_cb("python",
                                   NULL,
                                   arkime_python_http_on_url,
                                   arkime_python_http_on_header_field,
                                   arkime_python_http_on_header_field_raw,
                                   arkime_python_http_on_header_value,
                                   arkime_python_http_on_headers_complete,
                                   arkime_python_http_on_body,
                                   arkime_python_http_on_message_complete);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_register_http_cb(PyObject UNUSED(*self), PyObject *args)
{
    int       type;
    PyObject *py_callback_obj;

    // i: type
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "iO", &type, &py_callback_obj)) {
        return NULL;
    }

    if (type < 0 || type >= ARKIME_PY_HTTP_MAX) {
        PyErr_SetString(PyExc_ValueError, "Type must be one of the arkime.HTTP_* constants.");
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }

    if (arkimePacketThread != -1) {
        PyErr_SetString(PyExc_RuntimeError, "arkime.register_http_cb() can only be called at start up.");
        return NULL;
    }

    // Scripts are also loaded into the reader interpreters, which never see http
    if (loadingThread == -1) {
        Py_RETURN_NONE;
    }

    char name[32];
    snprintf(name, sizeof(name), ":http_%d", type);

    // Checked in every interpreter before the callback is saved, they all have to save the same callbacks
    // in the same order, a callback saved by some and not others would be NULL on their threads
    if (httpCbsLoaded[loadingThread][type] >= ARKIME_PY_HTTP_MAX_CBS) {
        PyErr_Format(PyExc_RuntimeError, "Can't have more than %d http callbacks of the same type.", ARKIME_PY_HTTP_MAX_CBS);
        return NULL;
    }
    httpCbsLoaded[loadingThread][type]++;

    Py_INCREF(py_callback_obj);
    ArkimePyCbMap_t *map = arkime_python_save_callback(name, py_callback_obj, TRUE);

    if (map) {
        arkime_python_http_register_all();
        httpCbs[type][httpCbsCnt[type]++] = map;
    }

    Py_RETURN_NONE;
}
///////////////////////////////////////////////////////////////////////////////
// Events
///////////////////////////////////////////////////////////////////////////////
/******************************************************************************/
// The callback gets the session and the event's arguments in its order, as many as it takes
typedef struct {
    char            *name;
    ArkimePyCbMap_t *map;
    int              numArgs;                          // -1 for every argument
} ArkimePyEventSub_t;

LOCAL GPtrArray *pyEventSubs;

/******************************************************************************/
LOCAL void arkime_python_event_sub_free(gpointer data)
{
    ArkimePyEventSub_t *sub = data;
    g_free(sub->name);
    ARKIME_TYPE_FREE(ArkimePyEventSub_t, sub);
}
/******************************************************************************/
LOCAL void arkime_python_event_cb(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int nargs, void *uw)
{
    ArkimePyEventSub_t *sub = uw;
    const int           thread = arkimePacketThread;

    if (thread < 0 || !packetThreadState[thread] || !sub->map->cb[thread])
        return;

    // A parser run from inside a python callback already has the thread state
    const gboolean nested = PyThreadState_GetUnchecked() != NULL;
    if (!nested)
        PyEval_RestoreThread(packetThreadState[thread]);

    // surrogateescape keeps bytes that aren't utf-8, encode gets them back
    const int  num = sub->numArgs < 0 ? nargs : MIN(sub->numArgs, nargs);
    PyObject  *stack[1 + ARKIME_EVENT_MAX_ARGS];
    int        n = 0;

    stack[n] = PyLong_FromVoidPtr(session);
    gboolean ok = stack[n++] != NULL;
    for (int i = 0; ok && i < num; i++) {
        if (args[i].type == 'i')
            stack[n] = PyLong_FromLongLong(args[i].num);
        else if (args[i].type == 'b')
            stack[n] = PyBytes_FromStringAndSize(args[i].str, args[i].len);
        else
            stack[n] = PyUnicode_DecodeUTF8(args[i].str, args[i].len, "surrogateescape");
        ok = stack[n++] != NULL;
    }

    PyObject *result = ok ? PyObject_Vectorcall(sub->map->cb[thread], stack, n, NULL) : NULL;

    if (result) {
        Py_DECREF(result);
    } else {
        PyErr_Print();
        LOG_RATE(60, "Error calling Python handler for event '%s', skipping", sub->name);
    }

    for (int i = 0; i < n; i++)
        Py_XDECREF(stack[i]);

    if (!nested)
        PyEval_SaveThread();
}
/******************************************************************************/
LOCAL PyObject *arkime_python_event_subscribe(PyObject UNUSED(*self), PyObject *args)
{
    const char *name;
    PyObject   *py_callback_obj;
    PyObject   *py_filters = NULL;
    int         numArgs = -1;

    // s: event name
    // O: callback, called with the session and then the event's arguments in its order
    // O: optional dict of argument name to the value it must have
    // i: optional number of the event's arguments the callback takes, every argument when not given
    if (!PyArg_ParseTuple(args, "sO|Oi", &name, &py_callback_obj, &py_filters, &numArgs)) {
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }

    if (py_filters == Py_None)
        py_filters = NULL;
    if (py_filters && !PyDict_Check(py_filters)) {
        PyErr_SetString(PyExc_TypeError, "Filters must be a dict.");
        return NULL;
    }


    if (arkimePacketThread != -1) {
        PyErr_SetString(PyExc_RuntimeError, "arkime.event_subscribe() can only be called at start up.");
        return NULL;
    }

    // Scripts are also loaded into the reader interpreters, which never see sessions
    if (loadingThread == -1) {
        Py_RETURN_NONE;
    }

    const char *filterArgs[ARKIME_EVENT_MAX_FILTERS];
    const char *filterValues[ARKIME_EVENT_MAX_FILTERS];
    PyObject   *py_values[ARKIME_EVENT_MAX_FILTERS];
    int         numFilters = 0;
    gboolean    ok = TRUE;

    PyObject   *key, *value;
    Py_ssize_t  pos = 0;
    while (ok && py_filters && PyDict_Next(py_filters, &pos, &key, &value)) {
        if (numFilters >= ARKIME_EVENT_MAX_FILTERS) {
            PyErr_Format(PyExc_ValueError, "At most %d filters for an event.", ARKIME_EVENT_MAX_FILTERS);
            ok = FALSE;
            break;
        }
        py_values[numFilters] = PyObject_Str(value);
        if (!py_values[numFilters]) {
            ok = FALSE;
            break;
        }
        filterArgs[numFilters] = PyUnicode_Check(key) ? PyUnicode_AsUTF8(key) : NULL;
        filterValues[numFilters] = PyUnicode_AsUTF8(py_values[numFilters]);
        numFilters++;
        if (!filterArgs[numFilters - 1] || !filterValues[numFilters - 1]) {
            if (!PyErr_Occurred())
                PyErr_SetString(PyExc_TypeError, "Filter names must be strings.");
            ok = FALSE;
        }
    }

    if (ok) {
        // Only the first interpreter to register gets the map back and subscribes
        Py_INCREF(py_callback_obj);
        ArkimePyCbMap_t *map = arkime_python_save_callback(":event", py_callback_obj, TRUE);
        if (map) {
            ArkimePyEventSub_t *sub = ARKIME_TYPE_ALLOC0(ArkimePyEventSub_t);
            sub->name = g_strdup(name);
            sub->map = map;
            sub->numArgs = numArgs;
            g_ptr_array_add(pyEventSubs, sub);
            arkime_event_subscribe(name, numFilters, filterArgs, filterValues, arkime_python_event_cb, sub);
        }
    }

    for (int i = 0; i < numFilters; i++)
        Py_DECREF(py_values[i]);

    if (!ok)
        return NULL;

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_nets(PyObject UNUSED(*self), PyObject *args)
{
    const char *spec;

    // s: ips, cidrs and $shortcuts separated by ; or ,
    if (!PyArg_ParseTuple(args, "s", &spec)) {
        return NULL;
    }

    // Sets are made while loading, making one can read the db.  A reader interpreter
    // loads the script after the packet ones, so there the set is already made.
    if (loadingThread == -1 && arkimePacketThread != -1) {
        PyErr_SetString(PyExc_RuntimeError, "Networks can only be made while the script is loading");
        return NULL;
    }

    return PyCapsule_New(arkime_nets_get(spec), "arkime.nets", NULL);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_nets_has(PyObject UNUSED(*self), PyObject *args)
{
    PyObject   *py_nets;
    const char *ip;

    // O: what arkime.nets returned
    // z: ip as text, None is never in a set
    if (!PyArg_ParseTuple(args, "Oz", &py_nets, &ip)) {
        return NULL;
    }

    const ArkimeNets_t *nets = PyCapsule_GetPointer(py_nets, "arkime.nets");
    if (!nets) {
        return NULL;
    }

    return PyBool_FromLong(arkime_nets_has_str(nets, ip));
}
/******************************************************************************/
LOCAL PyObject *arkime_python_counter(PyObject UNUSED(*self), PyObject *args)
{
    const char *name;
    int         window;
    int         maxKeys = 0;

    if (!PyArg_ParseTuple(args, "si|i", &name, &window, &maxKeys)) {
        return NULL;
    }

    // There are a fixed number of counters, a script making them as it runs would use them up
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "arkime.counter() can only be called at start up.");
        return NULL;
    }

    return PyLong_FromLong(arkime_counter_define(name, window, maxKeys));
}
/******************************************************************************/
LOCAL PyObject *arkime_python_detection_define(PyObject UNUSED(*self), PyObject *args)
{
    const char *id;
    const char *spec = "";

    if (!PyArg_ParseTuple(args, "s|s", &id, &spec)) {
        return NULL;
    }

    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "arkime.detection_define() can only be called at start up.");
        return NULL;
    }

    return PyLong_FromLong(arkime_detection_define(id, spec));
}
/******************************************************************************/
// The bytes of a str or bytes from a script. The strings events give a script can hold
// surrogateescape for bytes that aren't utf-8, so turn those back into the bytes.
typedef struct {
    PyObject   *obj;    // holds str, NULL when there isn't one
    const char *str;
    Py_ssize_t  len;
} ArkimePyBytes_t;

LOCAL gboolean arkime_python_bytes_get(PyObject *value, ArkimePyBytes_t *bytes)
{
    bytes->obj = NULL;
    if (PyUnicode_Check(value)) {
        bytes->str = PyUnicode_AsUTF8AndSize(value, &bytes->len);
        if (bytes->str) {
            Py_INCREF(value);
            bytes->obj = value;
            return TRUE;
        }
        PyErr_Clear();
        bytes->obj = PyUnicode_AsEncodedString(value, "utf-8", "surrogateescape");
    } else if (PyObject_CheckBuffer(value)) {
        bytes->obj = PyBytes_FromObject(value);
    } else {
        PyErr_Format(PyExc_TypeError, "expected str or bytes, not %R", (PyObject *)Py_TYPE(value));
    }
    if (!bytes->obj)
        return FALSE;
    bytes->str = PyBytes_AS_STRING(bytes->obj);
    bytes->len = PyBytes_GET_SIZE(bytes->obj);
    return TRUE;
}
/******************************************************************************/
// For O& in PyArg_Parse, which calls it with a NULL value to clean up if a later argument is bad.
// Otherwise the caller has to Py_XDECREF obj.
LOCAL int arkime_python_bytes_arg(PyObject *value, void *uw)
{
    ArkimePyBytes_t *bytes = uw;
    if (!value) {
        Py_CLEAR(bytes->obj);
        return 1;
    }
    return arkime_python_bytes_get(value, bytes) ? Py_CLEANUP_SUPPORTED : 0;
}
/******************************************************************************/
// The same, but None is allowed
LOCAL int arkime_python_bytes_none_arg(PyObject *value, void *uw)
{
    if (value == Py_None)
        return 1;
    return arkime_python_bytes_arg(value, uw);
}
/******************************************************************************/
// One python value into the evidence, lists of strings or numbers stay lists
LOCAL void arkime_python_evidence_value(ArkimeDetectionEvidence_t *ev, const char *key, PyObject *value)
{
    if (value == Py_None)
        return;
    if (PyBool_Check(value)) {
        arkime_detection_evidence_bool(ev, key, value == Py_True);
        return;
    }
    if (PyLong_Check(value)) {
        int overflow = 0;
        const long long v = PyLong_AsLongLongAndOverflow(value, &overflow);
        if (!overflow) {
            arkime_detection_evidence_int(ev, key, v);
            return;
        }
        PyErr_Clear();
    } else if (PyFloat_Check(value)) {
        arkime_detection_evidence_double(ev, key, PyFloat_AsDouble(value));
        return;
    } else if (PyBytes_Check(value)) {
        arkime_detection_evidence_str(ev, key, PyBytes_AS_STRING(value), PyBytes_GET_SIZE(value));
        return;
    } else if (PyList_Check(value) || PyTuple_Check(value)) {
        PyObject *seq = PySequence_Fast(value, "evidence list");
        if (!seq) {
            PyErr_Clear();
            return;
        }
        const Py_ssize_t n = MIN(PySequence_Fast_GET_SIZE(seq), 64);
        PyObject **items = PySequence_Fast_ITEMS(seq);
        gboolean   ints = TRUE;
        for (Py_ssize_t i = 0; i < n; i++) {
            if (!PyLong_Check(items[i]) || PyBool_Check(items[i]))
                ints = FALSE;
        }
        if (ints && n) {
            int64_t nums[64];
            for (Py_ssize_t i = 0; i < n; i++)
                nums[i] = PyLong_AsLongLong(items[i]);
            PyErr_Clear();
            arkime_detection_evidence_int_array(ev, key, nums, n);
        } else {
            const char *strs[64];
            int         lens[64];
            PyObject   *strObjs[64];
            int         num = 0;
            for (Py_ssize_t i = 0; i < n; i++) {
                PyObject *str = PyObject_Str(items[i]);
                ArkimePyBytes_t bytes;
                if (!str || !arkime_python_bytes_get(str, &bytes)) {
                    PyErr_Clear();
                    Py_XDECREF(str);
                    continue;
                }
                Py_DECREF(str);
                strObjs[num] = bytes.obj;
                strs[num] = bytes.str;
                lens[num++] = bytes.len;
            }
            arkime_detection_evidence_str_array(ev, key, strs, lens, num);
            for (int i = 0; i < num; i++)
                Py_DECREF(strObjs[i]);
        }
        Py_DECREF(seq);
        return;
    }

    PyObject *str = PyObject_Str(value);
    ArkimePyBytes_t bytes;
    if (str && arkime_python_bytes_get(str, &bytes)) {
        arkime_detection_evidence_str(ev, key, bytes.str, bytes.len);
        Py_DECREF(bytes.obj);
    } else {
        PyErr_Clear();
    }
    Py_XDECREF(str);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_count(PyObject UNUSED(*self), PyObject *args)
{
    PyObject   *py_session_obj;
    int             counter;
    ArkimePyBytes_t key = {0};
    unsigned int    inc = 1;

    if (!PyArg_ParseTuple(args, "OiO&|I", &py_session_obj, &counter, arkime_python_bytes_arg, &key, &inc)) {
        return NULL;
    }
    ArkimeSession_t *session = arkime_python_session_handle(py_session_obj);
    PyObject        *result = session ? PyLong_FromUnsignedLong(arkime_counter_add(counter, session, key.str, key.len, inc)) : NULL;
    Py_DECREF(key.obj);
    return result;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_count_unique(PyObject UNUSED(*self), PyObject *args)
{
    PyObject   *py_session_obj;
    int             counter;
    ArkimePyBytes_t key = {0};
    ArkimePyBytes_t value = {0};

    if (!PyArg_ParseTuple(args, "OiO&O&", &py_session_obj, &counter, arkime_python_bytes_arg, &key, arkime_python_bytes_arg, &value)) {
        return NULL;
    }
    ArkimeSession_t *session = arkime_python_session_handle(py_session_obj);
    PyObject        *result = session ? PyLong_FromUnsignedLong(arkime_counter_add_unique(counter, session, key.str, key.len, value.str, value.len)) : NULL;
    Py_DECREF(key.obj);
    Py_DECREF(value.obj);
    return result;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_detect_add(PyObject *py_session_obj, int rule, const ArkimePyBytes_t *msg, PyObject *evidence, const ArkimePyBytes_t *identifier)
{
    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    if (rule < 0 || rule >= arkime_detection_rule_count()) {
        PyErr_SetString(PyExc_ValueError, "Not a rule from arkime.detection");
        return NULL;
    }

    ArkimeDetectionEvidence_t  ev;
    ArkimeDetectionEvidence_t *evp = NULL;
    if (evidence != Py_None) {
        if (!PyDict_Check(evidence)) {
            PyErr_SetString(PyExc_TypeError, "evidence must be a dict");
            return NULL;
        }
        arkime_detection_evidence_init(&ev);
        PyObject  *key, *value;
        Py_ssize_t pos = 0;
        while (PyDict_Next(evidence, &pos, &key, &value)) {
            if (!PyUnicode_Check(key))
                continue;
            ArkimePyBytes_t k;
            if (!arkime_python_bytes_get(key, &k)) {
                PyErr_Clear();
                continue;
            }
            arkime_python_evidence_value(&ev, k.str, value);
            Py_DECREF(k.obj);
        }
        evp = &ev;
    }

    return PyBool_FromLong(arkime_detection_add(session, rule, msg->str, msg->len, evp, identifier->str, identifier->len));
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_detect(PyObject UNUSED(*self), PyObject *args, PyObject *kwargs)
{
    static char *kwlist[] = {"session", "rule", "message", "evidence", "identifier", NULL};
    PyObject       *py_session_obj;
    int             rule;
    ArkimePyBytes_t msg = {0};
    PyObject       *evidence = Py_None;
    ArkimePyBytes_t identifier = {0};

    // O: session, i: rule, O&: message, O: evidence dict, O&: identifier
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "Oi|O&OO&", kwlist, &py_session_obj, &rule, arkime_python_bytes_none_arg, &msg, &evidence, arkime_python_bytes_none_arg, &identifier)) {
        return NULL;
    }

    PyObject *result = arkime_python_session_detect_add(py_session_obj, rule, &msg, evidence, &identifier);
    Py_XDECREF(msg.obj);
    Py_XDECREF(identifier.obj);
    return result;
}
/******************************************************************************/
// Append ";key:value" to a spec, bools are true/false and lists are comma separated
LOCAL int arkime_python_spec_append(GString *spec, const char *key, PyObject *value)
{
    if (value == Py_None)
        return 0;

    if (spec->len)
        g_string_append_c(spec, ';');
    g_string_append_printf(spec, "%s:", key);

    if (PyBool_Check(value)) {
        g_string_append(spec, value == Py_True ? "true" : "false");
        return 0;
    }

    PyObject *items = NULL;
    if (PyList_Check(value) || PyTuple_Check(value) || PyAnySet_Check(value)) {
        items = PySequence_Fast(value, "");
        if (!items)
            return -1;
    }

    const Py_ssize_t n = items ? PySequence_Fast_GET_SIZE(items) : 1;
    for (Py_ssize_t i = 0; i < n; i++) {
        PyObject *str = PyObject_Str(items ? PySequence_Fast_GET_ITEM(items, i) : value);
        const char *cstr = str ? PyUnicode_AsUTF8(str) : NULL;
        if (!cstr) {
            Py_XDECREF(str);
            Py_XDECREF(items);
            return -1;
        }
        if (i > 0)
            g_string_append_c(spec, ',');
        g_string_append(spec, cstr);
        Py_DECREF(str);
    }
    Py_XDECREF(items);
    return 0;
}
/******************************************************************************/
LOCAL int arkime_python_spec_append_kwargs(GString *spec, PyObject *kwargs, const char *skip)
{
    PyObject   *key, *value;
    Py_ssize_t  pos = 0;
    while (kwargs && PyDict_Next(kwargs, &pos, &key, &value)) {
        const char *k = PyUnicode_AsUTF8(key);
        if (!k)
            return -1;
        if (skip && strcmp(k, skip) == 0)
            continue;
        if (arkime_python_spec_append(spec, k, value) != 0)
            return -1;
    }
    return 0;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_spec_call(PyCFunction func, const char *name, GString *spec)
{
    PyObject *args = Py_BuildValue("(ss)", name, spec->str);
    g_string_free(spec, TRUE);
    if (!args)
        return NULL;
    PyObject *result = func(NULL, args);
    Py_DECREF(args);
    return result;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_field(PyObject UNUSED(*self), PyObject *args, PyObject *kwargs)
{
    const char *expression;
    PyObject   *kind = NULL;

    if (!PyArg_ParseTuple(args, "s|O", &expression, &kind))
        return NULL;
    PyObject *kwKind = kwargs ? PyDict_GetItemString(kwargs, "kind") : NULL;
    if (kind && kwKind) {
        PyErr_SetString(PyExc_TypeError, "field() got multiple values for argument 'kind'");
        return NULL;
    }
    if (!kind)
        kind = kwKind;

    GString *spec = g_string_new(NULL);
    if (!kind || kind == Py_None)
        g_string_append(spec, "kind:termfield");
    if ((kind && arkime_python_spec_append(spec, "kind", kind) != 0) ||
        arkime_python_spec_append_kwargs(spec, kwargs, "kind") != 0) {
        g_string_free(spec, TRUE);
        return NULL;
    }
    PyObject *db = kwargs ? PyDict_GetItemString(kwargs, "db") : NULL;
    if (!db || db == Py_None)
        g_string_append_printf(spec, ";db:%s", expression);

    return arkime_python_spec_call(arkime_python_field_define, expression, spec);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_detection(PyObject UNUSED(*self), PyObject *args, PyObject *kwargs)
{
    const char *id;

    if (!PyArg_ParseTuple(args, "s", &id))
        return NULL;

    GString *spec = g_string_new(NULL);
    if (arkime_python_spec_append_kwargs(spec, kwargs, NULL) != 0) {
        g_string_free(spec, TRUE);
        return NULL;
    }

    return arkime_python_spec_call(arkime_python_detection_define, id, spec);
}
/******************************************************************************/
// The decorator arkime.on returns, self is (event, filters)
LOCAL PyObject *arkime_python_on_decorator(PyObject *self, PyObject *handler)
{
    // The event's arguments go to the handler in order, as many as it takes after the session,
    // or every one when it takes *args or its parameters can't be read, like a functools.partial
    long      numArgs = -1;
    PyObject *code = PyObject_GetAttrString(handler, "__code__");
    if (!code) {
        PyErr_Clear();
    } else {
        PyObject *argcount = PyObject_GetAttrString(code, "co_argcount");
        PyObject *flags = PyObject_GetAttrString(code, "co_flags");
        Py_DECREF(code);
        if (!argcount || !flags) {
            Py_XDECREF(argcount);
            Py_XDECREF(flags);
            return NULL;
        }
        // A bound method's code counts self too
        const long skip = PyMethod_Check(handler) ? 2 : 1;
        if (!(PyLong_AsLong(flags) & CO_VARARGS))
            numArgs = MAX(PyLong_AsLong(argcount) - skip, 0);
        Py_DECREF(argcount);
        Py_DECREF(flags);
    }

    PyObject *args = Py_BuildValue("(OOOl)", PyTuple_GET_ITEM(self, 0), handler, PyTuple_GET_ITEM(self, 1), numArgs);
    if (!args)
        return NULL;

    PyObject *result = arkime_python_event_subscribe(NULL, args);
    Py_DECREF(args);
    if (!result)
        return NULL;
    Py_DECREF(result);

    Py_INCREF(handler);
    return handler;
}

LOCAL PyMethodDef arkime_python_on_decorator_def = {"on_decorator", arkime_python_on_decorator, METH_O, NULL};
/******************************************************************************/
LOCAL PyObject *arkime_python_on(PyObject UNUSED(*self), PyObject *args, PyObject *kwargs)
{
    PyObject *event;

    if (!PyArg_ParseTuple(args, "U", &event))
        return NULL;

    PyObject *state = Py_BuildValue("(OO)", event, kwargs ? kwargs : Py_None);
    if (!state)
        return NULL;

    PyObject *decorator = PyCFunction_New(&arkime_python_on_decorator_def, state);
    Py_DECREF(state);
    return decorator;
}

/******************************************************************************/
LOCAL PyMethodDef arkime_methods[] = {
    { "register_tcp_classifier", arkime_python_register_tcp_classifier, METH_VARARGS, NULL },
    { "register_udp_classifier", arkime_python_register_udp_classifier, METH_VARARGS, NULL },
    { "register_sctp_classifier", arkime_python_register_sctp_classifier, METH_VARARGS, NULL },
    { "register_sctp_protocol_classifier", arkime_python_register_sctp_protocol_classifier, METH_VARARGS, NULL },
    { "register_port_classifier", arkime_python_register_port_classifier, METH_VARARGS, NULL },
    { "register_save", arkime_python_register_save, METH_VARARGS, NULL },
    { "register_pre_save", arkime_python_register_pre_save, METH_VARARGS, NULL },
    { "register_http_cb", arkime_python_register_http_cb, METH_VARARGS, NULL },
    { "field_define", arkime_python_field_define, METH_VARARGS, NULL },
    { "field_get", arkime_python_field_get, METH_VARARGS, NULL },
    { "config", arkime_python_config, METH_VARARGS, NULL },
    { "event_subscribe", arkime_python_event_subscribe, METH_VARARGS, NULL },
    { "nets", arkime_python_nets, METH_VARARGS, NULL },
    { "detection_define", arkime_python_detection_define, METH_VARARGS, NULL },
    { "counter", arkime_python_counter, METH_VARARGS, NULL },
    { "nets_has", arkime_python_nets_has, METH_VARARGS, NULL },
    {
        "on", (PyCFunction)(void (*)(void))arkime_python_on, METH_VARARGS | METH_KEYWORDS,
        "on(event, **filters)\n--\n\nDecorator, call the function each time the event fires. Its first parameter is the session,\n"
        "the same opaque handle every arkime_session function takes, the rest are the event arguments\n"
        "it wants, by name. Keyword arguments are event arguments that must have that value, checked\n"
        "before python is called, strings ignoring case."
    },
    {
        "field", (PyCFunction)(void (*)(void))arkime_python_field, METH_VARARGS | METH_KEYWORDS,
        "field(expression, kind='termfield', **attrs)\n--\n\nDefine a session field, attrs are friendly, help, group, category, db ..."
    },
    {
        "detection", (PyCFunction)(void (*)(void))arkime_python_detection, METH_VARARGS | METH_KEYWORDS,
        "detection(id, **attrs)\n--\n\nDefine a detection rule, returns what arkime_session.detect takes. attrs are name, severity\n"
        "(high, medium, low, info), category, ruleset, reference, cve and mitre (a string or a list),\n"
        "scope (session, src, dst, pair, global), suppress seconds, sid, rev, session (False to not add\n"
        "the detection fields to the session) and tag."
    },
    {NULL, NULL, 0, NULL}
};

LOCAL struct PyModuleDef arkime_module = {
    PyModuleDef_HEAD_INIT,
    "arkime",
    NULL,     // module documentation, may be NULL
    sizeof(ArkimeState),
    arkime_methods,
    NULL,     // m_slots
    NULL,     // m_traverse
    NULL,     // m_clear
    NULL      // m_free
};

///////////////////////////////////////////////////////////////////////////////
// Arkime Session
///////////////////////////////////////////////////////////////////////////////
/******************************************************************************/
typedef struct {
    int dummy_value; // Example placeholder for session-specific data
} ArkimeSessionState;

/******************************************************************************/
LOCAL int arkime_python_session_parsers_cb(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    PyEval_RestoreThread(packetThreadState[arkimePacketThread]);

    PyObject *py_callback_obj = (PyObject *)uw;
    PyObject *py_packet_memview = PyMemoryView_FromMemory((char *)data, remaining, PyBUF_READ);
    PyObject *py_session_opaque_ptr = PyLong_FromVoidPtr(session);

    PyObject *py_args = Py_BuildValue("(OOii)", py_session_opaque_ptr, py_packet_memview, remaining, which);

    if (!py_args) {
        PyErr_Print();
        LOGEXIT("Error building arguments tuple for Python callback");
    }

    PyObject *result = PyObject_CallObject(py_callback_obj, py_args);
    int resultn = 0;
    if (result == NULL) {
        PyErr_Print(); // Print any unhandled Python exceptions from the callback
        LOG("Error calling Python callback function from C");
        resultn = -1; // Indicate an error
    } else {
        if (PyLong_Check(result))
            resultn = arkime_python_result_int(result);
        Py_DECREF(result); // Decrement reference count of the Python result object
    }

    arkime_python_view_done(py_packet_memview);
    Py_XDECREF(py_packet_memview);
    Py_XDECREF(py_args);
    Py_XDECREF(py_session_opaque_ptr);

    PyEval_SaveThread();

    return resultn;
}

/******************************************************************************/
// Free callbacks are invoked from pure C session-teardown paths where no
// Python thread state is current, but can also run inside a Python callback
// via arkime_parsers_unregister where it is. Deallocating (refcount 0)
// without a thread state crashes in func_dealloc, so attach first if needed.
LOCAL void arkime_python_decref_threaded(PyObject *obj)
{
    if (PyThreadState_GetUnchecked()) {
        Py_DECREF(obj);
    } else if (arkimePacketThread >= 0 && packetThreadState[arkimePacketThread]) {
        PyEval_RestoreThread(packetThreadState[arkimePacketThread]);
        Py_DECREF(obj);
        PyEval_SaveThread();
    }
    // else: interpreter for this thread is gone (shutdown), leak the ref
}
/******************************************************************************/
LOCAL void arkime_python_session_parsers_free_cb(ArkimeSession_t UNUSED(*session), void *uw)
{
    PyObject *py_callback_obj = (PyObject *)uw;
    arkime_python_decref_threaded(py_callback_obj);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_register_parser(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;
    PyObject *py_callback_obj;

    // O: session
    // O: callback
    if (!PyArg_ParseTuple(args, "OO", &py_session_obj, &py_callback_obj)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }
    // A classifier runs for both directions, so the same callback is often registered twice.
    // The register ignores the second one, which would leave a reference nothing releases.
    for (int i = 0; i < session->parserNum; i++) {
        if (session->parserInfo[i].parserFunc == arkime_python_session_parsers_cb && session->parserInfo[i].uw == py_callback_obj)
            Py_RETURN_NONE;
    }

    Py_INCREF(py_callback_obj);

    arkime_parsers_register2(
        session,
        arkime_python_session_parsers_cb,
        py_callback_obj,
        arkime_python_session_parsers_free_cb,
        NULL);
    Py_RETURN_NONE;
}
/******************************************************************************/
// Parser buf support - stores callback + parser_buf together
typedef struct {
    PyObject         *callback;
    ArkimeParserBuf_t *pb;
} ArkimePyParserBufInfo_t;

/******************************************************************************/
LOCAL int arkime_python_session_parsers_buf_cb(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimePyParserBufInfo_t *info = (ArkimePyParserBufInfo_t *)uw;

    // Add incoming data to the parser buffer
    arkime_parser_buf_add(info->pb, which, data, len);

    PyEval_RestoreThread(packetThreadState[arkimePacketThread]);

    // Create memoryview of the buffered data
    PyObject *py_buf_memview = PyMemoryView_FromMemory((char *)info->pb->buf[which], info->pb->len[which], PyBUF_READ);
    PyObject *py_session_opaque_ptr = PyLong_FromVoidPtr(session);
    PyObject *py_pb_opaque_ptr = PyLong_FromVoidPtr(info->pb);

    PyObject *py_args = Py_BuildValue("(OOOi)", py_session_opaque_ptr, py_pb_opaque_ptr, py_buf_memview, which);

    if (!py_args) {
        PyErr_Print();
        LOGEXIT("Error building arguments tuple for Python parser_buf callback");
    }

    PyObject *result = PyObject_CallObject(info->callback, py_args);
    int resultn = 0;
    if (result == NULL) {
        PyErr_Print();
        LOG("Error calling Python parser_buf callback function from C");
        resultn = -1;
    } else {
        if (PyLong_Check(result))
            resultn = arkime_python_result_int(result);
        Py_DECREF(result);
    }

    arkime_python_view_done(py_buf_memview);
    Py_XDECREF(py_buf_memview);
    Py_XDECREF(py_args);
    Py_XDECREF(py_session_opaque_ptr);
    Py_XDECREF(py_pb_opaque_ptr);

    PyEval_SaveThread();

    return resultn;
}
/******************************************************************************/
LOCAL void arkime_python_session_parsers_buf_free_cb(ArkimeSession_t UNUSED(*session), void *uw)
{
    ArkimePyParserBufInfo_t *info = (ArkimePyParserBufInfo_t *)uw;
    arkime_python_decref_threaded(info->callback);
    arkime_parser_buf_free(info->pb);
    ARKIME_TYPE_FREE(ArkimePyParserBufInfo_t, info);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_register_parser_buf(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;
    PyObject *py_callback_obj;

    if (!PyArg_ParseTuple(args, "OO", &py_session_obj, &py_callback_obj)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }
    Py_INCREF(py_callback_obj);

    ArkimePyParserBufInfo_t *info = ARKIME_TYPE_ALLOC(ArkimePyParserBufInfo_t);
    info->callback = py_callback_obj;
    info->pb = arkime_parser_buf_create();

    arkime_parsers_register2(
        session,
        arkime_python_session_parsers_buf_cb,
        info,
        arkime_python_session_parsers_buf_free_cb,
        NULL);
    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_parser_buf_del(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_pb_obj;
    int which;
    int len;

    if (!PyArg_ParseTuple(args, "Oii", &py_pb_obj, &which, &len)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(pb, ArkimeParserBuf_t, py_pb_obj);
    which &= 1;
    arkime_parser_buf_del(pb, which, len);
    // The callback's memoryview starts at buf, keep the remaining data there
    arkime_parser_buf_compact(pb, which);

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_parser_buf_skip(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_pb_obj;
    int which;
    int skip;

    if (!PyArg_ParseTuple(args, "Oii", &py_pb_obj, &which, &skip)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(pb, ArkimeParserBuf_t, py_pb_obj);
    which &= 1;
    arkime_parser_buf_skip(pb, which, skip);
    arkime_parser_buf_compact(pb, which);

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_add_tag(PyObject UNUSED(*self), PyObject *args)
{
    const char *tag_str;
    PyObject *py_session_obj;

    // O: session
    // s: tag
    if (!PyArg_ParseTuple(args, "Os", &py_session_obj, &tag_str)) {
        return NULL;
    }
    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);
    arkime_session_add_tag(session, tag_str);
    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_add_protocol(PyObject UNUSED(*self), PyObject *args)
{
    const char *protocol_str;
    PyObject *py_session_obj;

    if (!PyArg_ParseTuple(args, "Os", &py_session_obj, &protocol_str)) {
        return NULL;
    }
    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);
    arkime_session_add_protocol(session, protocol_str);
    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_confirm_protocol(PyObject UNUSED(*self), PyObject *args)
{
    const char *protocol_str;
    PyObject *py_session_obj;

    if (!PyArg_ParseTuple(args, "Os", &py_session_obj, &protocol_str)) {
        return NULL;
    }
    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);
    arkime_session_confirm_protocol(session, protocol_str);
    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_has_protocol(PyObject UNUSED(*self), PyObject *args)
{
    const char *protocol_str;
    PyObject *py_session_obj;

    if (!PyArg_ParseTuple(args, "Os", &py_session_obj, &protocol_str)) {
        return NULL;
    }
    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);
    if (arkime_session_has_protocol(session, protocol_str)) {
        Py_RETURN_TRUE;
    } else {
        Py_RETURN_FALSE;
    }
}
/******************************************************************************/
// Resolve a field from a field position or a field expression. Returns FALSE
// with an exception set when the argument is neither.
LOCAL gboolean arkime_python_field_pos(PyObject *py_field_obj, int *pos)
{
    if (PyLong_Check(py_field_obj)) {
        *pos = PyLong_AsLong(py_field_obj);
        return *pos != -1 || !PyErr_Occurred();
    }

    if (PyUnicode_Check(py_field_obj)) {
        const char *field = PyUnicode_AsUTF8(py_field_obj);
        if (!field)
            return FALSE;
        if (isdigit(field[0]))
            *pos = atoi(field);
        else
            *pos = arkime_field_by_exp_ignore_error(field);
        return TRUE;
    }

    PyErr_SetString(PyExc_TypeError, "Field must be a string or integer.");
    return FALSE;
}
/******************************************************************************/
// The field adds exit capture when the field is the wrong kind, so check here and raise instead.
// A field that doesn't exist is left for the add to turn down.
LOCAL gboolean arkime_python_field_is(int pos, gboolean isInt)
{
    if (pos < 0 || pos >= ARKIME_FIELDS_MAX || !config.fields[pos])
        return TRUE;

    const ArkimeFieldInfo_t *info = config.fields[pos];
    if (isInt ? ARKIME_FIELD_TYPE_IS_INT(info->type) : ARKIME_FIELD_TYPE_IS_STR(info->type))
        return TRUE;

    PyErr_Format(PyExc_TypeError, "Field %s isn't %s field", info->expression, isInt ? "an integer" : "a string");
    return FALSE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_add_int(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;
    PyObject *py_field_obj;
    long long value;

    if (!PyArg_ParseTuple(args, "OOL", &py_session_obj, &py_field_obj, &value)) {
        return NULL;
    }

    // Integer fields are 32 bits unsigned, a negative int is taken as its 32 bits like before
    if (value < INT_MIN || value > UINT32_MAX) {
        PyErr_SetString(PyExc_OverflowError, "value doesn't fit in 32 bits");
        return NULL;
    }

    int pos;
    if (!arkime_python_field_pos(py_field_obj, &pos))
        return NULL;

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);
    if (!arkime_python_field_is(pos, TRUE))
        return NULL;
    gboolean result = arkime_field_int_add(pos, session, (int)(uint32_t)value);

    if (result) {
        Py_RETURN_TRUE;
    } else {
        Py_RETURN_FALSE;
    }
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_add_string(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;
    PyObject *py_field_obj;
    const char *value;

    if (!PyArg_ParseTuple(args, "OOs", &py_session_obj, &py_field_obj, &value)) {
        return NULL;
    }

    int pos;
    if (!arkime_python_field_pos(py_field_obj, &pos))
        return NULL;

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);
    if (!arkime_python_field_is(pos, FALSE))
        return NULL;
    const char *result = arkime_field_string_add(pos, session, value, -1, TRUE);

    if (result) {
        Py_RETURN_TRUE;
    } else {
        Py_RETURN_FALSE;
    }
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_incref(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;

    if (!PyArg_ParseTuple(args, "O", &py_session_obj)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    // A save callback is too late, the session is freed as soon as the save callbacks return
    if (session == finalSaveSession) {
        PyErr_SetString(PyExc_RuntimeError, "The session is already being saved, use incref in a pre_save callback or earlier.");
        return NULL;
    }
    arkime_session_incr_outstanding(session);
    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_decref(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;

    if (!PyArg_ParseTuple(args, "O", &py_session_obj)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    // The count would wrap and the session would never be saved
    if (session->outstandingQueries == 0) {
        PyErr_SetString(PyExc_RuntimeError, "decref without an incref.");
        return NULL;
    }
    arkime_session_decr_outstanding(session);
    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_get(PyObject UNUSED(*self), PyObject *args)
{
    PyObject                    *py_list;
    const GArray                *iarray;
    GHashTable                  *ghash;
    GHashTableIter               iter;
    gpointer                     ikey;
    PyObject                    *py_session_obj;
    PyObject                    *py_field_obj;
    const ArkimeStringHashStd_t *shash;
    const ArkimeString_t        *hstring = NULL;
    const ArkimeIntHashStd_t    *ihash;
    const ArkimeInt_t           *hint;
    struct in6_addr             *ip6;
    char                         ipstr[INET6_ADDRSTRLEN + 10];

    if (!PyArg_ParseTuple(args, "OO", &py_session_obj, &py_field_obj)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    // Not a field capture defines, the value lives in the session itself
    if (PyUnicode_Check(py_field_obj) && PyUnicode_CompareWithASCIIString(py_field_obj, "ip.protocol") == 0)
        return PyLong_FromLong(session->ipProtocol);

    int pos;
    if (!arkime_python_field_pos(py_field_obj, &pos))
        return NULL;

    if (pos >= config.minInternalField && pos < ARKIME_FIELDS_MAX && config.fields[pos] && config.fields[pos]->getCb) {
        void *value = config.fields[pos]->getCb(session, pos);

        // An int is returned in the pointer itself, so 0 is a value
        if (config.fields[pos]->type == ARKIME_FIELD_TYPE_INT)
            return PyLong_FromLong((long)value);

        if (!value) {
            Py_RETURN_NONE;
        }

        switch (config.fields[pos]->type) {
        case ARKIME_FIELD_TYPE_IP: {
            ip6 = (struct in6_addr *)value;

            if (IN6_IS_ADDR_V4MAPPED(ip6)) {
                arkime_ip4tostr(ARKIME_V6_TO_V4(*ip6), ipstr, sizeof(ipstr));
            } else {
                inet_ntop(AF_INET6, ip6, ipstr, sizeof(ipstr));
            }
            return arkime_python_str(ipstr);
        }

        case ARKIME_FIELD_TYPE_STR:
            return arkime_python_str((const char *)value);

        case ARKIME_FIELD_TYPE_STR_ARRAY: {
            const GPtrArray *sarray = (const GPtrArray *)value;

            py_list = PyList_New(sarray->len);
            for (int i = 0; i < (int)sarray->len; i++) {
                const gchar *c_str = (const char *)g_ptr_array_index(sarray, i);
                PyObject *py_str = arkime_python_str(c_str);
                PyList_SetItem(py_list, i, py_str);
            }
            return py_list;
        }
        case ARKIME_FIELD_TYPE_STR_GHASH: {
            ghash = (GHashTable *)value;
            g_hash_table_iter_init(&iter, ghash);

            py_list = PyList_New(g_hash_table_size(ghash));
            int i = 0;
            while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                PyObject *py_str = arkime_python_str(ikey);
                PyList_SetItem(py_list, i, py_str);
                i++;
            }
            return py_list;
        }
        default:
            // Unsupported
            break;
        } /* switch */
        Py_RETURN_NONE;
    }

    // This session doesn't have this many fields or field isn't set
    if (pos < 0 || pos >= session->maxFields || !session->fields[pos])
        Py_RETURN_NONE;

    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_INT:
        return PyLong_FromLong((long)session->fields[pos]->i);

    case ARKIME_FIELD_TYPE_INT_ARRAY:
    case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
        iarray = session->fields[pos]->iarray;

        py_list = PyList_New(iarray->len);
        for (int i = 0; i < (int)iarray->len; i++) {
            PyList_SetItem(py_list, i, PyLong_FromUnsignedLong(g_array_index(iarray, uint32_t, i)));
        }
        return py_list;

    case ARKIME_FIELD_TYPE_INT_HASH: {
        ihash = session->fields[pos]->ihash;
        py_list = PyList_New(HASH_COUNT(i_, *ihash));
        int i = 0;
        HASH_FORALL2(i_, *ihash, hint) {
            PyList_SetItem(py_list, i, PyLong_FromUnsignedLong(hint->i_hash));
            i++;
        }
        return py_list;
    }

    case ARKIME_FIELD_TYPE_INT_GHASH: {
        ghash = session->fields[pos]->ghash;
        g_hash_table_iter_init(&iter, ghash);

        py_list = PyList_New(g_hash_table_size(ghash));
        int i = 0;
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            PyList_SetItem(py_list, i, PyLong_FromUnsignedLong((uint32_t)(unsigned long)ikey));
            i++;
        }
        return py_list;
    }

    case ARKIME_FIELD_TYPE_FLOAT:
        return PyFloat_FromDouble(session->fields[pos]->f);

    case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
        py_list = PyList_New(session->fields[pos]->farray->len);
        for (int i = 0; i < (int)session->fields[pos]->farray->len; i++) {
            PyList_SetItem(py_list, i, PyFloat_FromDouble(g_array_index(session->fields[pos]->farray, float, i)));
        }
        return py_list;

    case ARKIME_FIELD_TYPE_FLOAT_GHASH: {
        ghash = session->fields[pos]->ghash;
        g_hash_table_iter_init(&iter, ghash);

        py_list = PyList_New(g_hash_table_size(ghash));
        int i = 0;
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            PyList_SetItem(py_list, i, PyFloat_FromDouble(POINTER_TO_FLOAT(ikey)));
            i++;
        }
        return py_list;
    }

    case ARKIME_FIELD_TYPE_IP:
        ip6 = (struct in6_addr *)session->fields[pos]->ip;
        if (IN6_IS_ADDR_V4MAPPED(ip6)) {
            arkime_ip4tostr(ARKIME_V6_TO_V4(*ip6), ipstr, sizeof(ipstr));
        } else {
            inet_ntop(AF_INET6, ip6, ipstr, sizeof(ipstr));
        }
        return arkime_python_str(ipstr);

    case ARKIME_FIELD_TYPE_IP_GHASH: {
        ghash = session->fields[pos]->ghash;
        g_hash_table_iter_init(&iter, ghash);

        py_list = PyList_New(g_hash_table_size(ghash));
        int i = 0;
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            ip6 = (struct in6_addr *)ikey;
            if (IN6_IS_ADDR_V4MAPPED(ip6)) {
                arkime_ip4tostr(ARKIME_V6_TO_V4(*ip6), ipstr, sizeof(ipstr));
            } else {
                inet_ntop(AF_INET6, ip6, ipstr, sizeof(ipstr));
            }
            PyList_SetItem(py_list, i, arkime_python_str(ipstr));
            i++;
        }
        return py_list;
    }

    case ARKIME_FIELD_TYPE_STR:
        return arkime_python_str(session->fields[pos]->str);

    case ARKIME_FIELD_TYPE_STR_ARRAY:
        py_list = PyList_New(session->fields[pos]->sarray->len);
        for (int i = 0; i < (int)session->fields[pos]->sarray->len; i++) {
            PyList_SetItem(py_list, i, arkime_python_str((char *)g_ptr_array_index(session->fields[pos]->sarray, i)));
        }
        return py_list;

    case ARKIME_FIELD_TYPE_STR_HASH: {
        shash = session->fields[pos]->shash;
        py_list = PyList_New(HASH_COUNT(s_, *shash));
        int i = 0;

        HASH_FORALL2(s_, *shash, hstring) {
            PyList_SetItem(py_list, i, arkime_python_str(hstring->str));
            i++;
        }
        return py_list;
    }

    case ARKIME_FIELD_TYPE_STR_GHASH: {
        ghash = session->fields[pos]->ghash;
        g_hash_table_iter_init(&iter, ghash);

        py_list = PyList_New(g_hash_table_size(ghash));
        int i = 0;
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            PyList_SetItem(py_list, i, arkime_python_str((char *)ikey));
            i++;
        }

        return py_list;
    }
    case ARKIME_FIELD_TYPE_OBJECT:
        // Unsupported
        break;
    } /* switch */

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL void arkime_python_decref(gpointer data)
{
    Py_DECREF((PyObject *)data);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_set_attr(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;
    const char *key;
    PyObject *state_obj;

    if (!PyArg_ParseTuple(args, "OsO", &py_session_obj, &key, &state_obj)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    if (!session->pythonAttrs) {
        session->pythonAttrs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, arkime_python_decref);
    }

    Py_INCREF(state_obj);
    g_hash_table_replace(session->pythonAttrs, g_strdup(key), state_obj);

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_session_get_attr(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;
    const char *key;

    if (!PyArg_ParseTuple(args, "Os", &py_session_obj, &key)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);

    if (!session->pythonAttrs) {
        Py_RETURN_NONE;
    }

    PyObject *state = g_hash_table_lookup(session->pythonAttrs, key);
    if (state) {
        Py_INCREF(state);
        return state;
    }

    Py_RETURN_NONE;
}
/******************************************************************************/
// Is the source (which 0) or destination (which 1) of the session in what arkime.nets returned
LOCAL PyObject *arkime_python_session_in_nets(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_session_obj;
    PyObject *py_nets;
    int       which;

    if (!PyArg_ParseTuple(args, "OOi", &py_session_obj, &py_nets, &which)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(session, ArkimeSession_t, py_session_obj);
    const ArkimeNets_t *nets = PyCapsule_GetPointer(py_nets, "arkime.nets");
    if (!nets) {
        return NULL;
    }

    return PyBool_FromLong(arkime_nets_has(nets, which ? &session->addr2 : &session->addr1));
}
/******************************************************************************/
LOCAL PyMethodDef arkime_session_methods[] = {
    { "register_parser", arkime_python_session_register_parser, METH_VARARGS, NULL },
    { "register_parser_buf", arkime_python_session_register_parser_buf, METH_VARARGS, NULL },
    { "parser_buf_del", arkime_python_parser_buf_del, METH_VARARGS, NULL },
    { "parser_buf_skip", arkime_python_parser_buf_skip, METH_VARARGS, NULL },
    { "add_tag", arkime_python_session_add_tag, METH_VARARGS, NULL },
    { "add_protocol", arkime_python_session_add_protocol, METH_VARARGS, NULL },
    { "confirm_protocol", arkime_python_session_confirm_protocol, METH_VARARGS, NULL },
    { "has_protocol", arkime_python_session_has_protocol, METH_VARARGS, NULL },
    { "add_int", arkime_python_session_add_int, METH_VARARGS, NULL },
    { "add_string", arkime_python_session_add_string, METH_VARARGS, NULL },
    { "incref", arkime_python_session_incref, METH_VARARGS, NULL },
    { "decref", arkime_python_session_decref, METH_VARARGS, NULL },
    { "get", arkime_python_session_get, METH_VARARGS, NULL },
    { "set_attr", arkime_python_session_set_attr, METH_VARARGS, NULL },
    { "get_attr", arkime_python_session_get_attr, METH_VARARGS, NULL },
    { "in_nets", arkime_python_session_in_nets, METH_VARARGS, NULL },
    { "detect", (PyCFunction)(void (*)(void))arkime_python_session_detect, METH_VARARGS | METH_KEYWORDS, NULL },
    { "count", arkime_python_session_count, METH_VARARGS, NULL },
    { "count_unique", arkime_python_session_count_unique, METH_VARARGS, NULL },
    {NULL, NULL, 0, NULL} // Sentinel
};
/******************************************************************************/
LOCAL struct PyModuleDef arkime_session_module = {
    PyModuleDef_HEAD_INIT,
    "arkime_session", // name of module (lowercase with underscore)
    NULL,            // module documentation, may be NULL
    sizeof(ArkimeSessionState), // m_size: Size of per-interpreter state for this module
    arkime_session_methods,
    NULL,     // m_slots
    NULL,     // m_traverse
    NULL,     // m_clear
    NULL      // m_free
};
/******************************************************************************/
// g_hash_table_foreach_steal callback, frees the key and leaves the value alone
LOCAL gboolean arkime_python_attr_steal(gpointer key, gpointer UNUSED(value), gpointer UNUSED(user_data))
{
    g_free(key);
    return TRUE;
}
/******************************************************************************/
// The attr values belong to the interpreter of the packet thread that owns the session
void arkime_python_session_free(ArkimeSession_t *session)
{
    if (!session->pythonAttrs)
        return;

    PyThreadState *state = arkimePacketThread >= 0 ? packetThreadState[arkimePacketThread] : NULL;

    if (PyThreadState_GetUnchecked()) {
        // A session is freed from inside a callback when arkime_session.decref
        // finishes the last outstanding request, which already has the thread state
        g_hash_table_destroy(session->pythonAttrs);
    } else if (state) {
        PyEval_RestoreThread(state);
        g_hash_table_destroy(session->pythonAttrs);
        PyEval_SaveThread();
    } else {
        // The interpreter has ended and took the values with it
        g_hash_table_foreach_steal(session->pythonAttrs, arkime_python_attr_steal, NULL);
        g_hash_table_destroy(session->pythonAttrs);
    }
    session->pythonAttrs = NULL;
}
/******************************************************************************/
LOCAL void arkime_python_packet_load_file(const char *file)
{
    // Make sure all the threads have been initialized before proceeding
    for (int i = 0; i < config.packetThreads; i++) {
        while (packetThreadState[i] == NULL) {
            // Wait for the thread state to be initialized
            usleep(1000); // Sleep for 1ms to avoid busy waiting
        }
    }

    // Acquire the GIL for this thread's initial interpreter (main interpreter)
    PyGILState_STATE gstate = PyGILState_Ensure();

    for (int i = 0; i < config.packetThreads; i++) {
        loadingThread = i;
        PyThreadState* target_tstate = packetThreadState[i];

        // Temporarily swap to the target sub-interpreter's state
        PyThreadState* current_tstate_before_swap = PyThreadState_Swap(target_tstate);

        FILE *fp = fopen(file, "r");
        if (!fp) {
            LOG("Error opening '%s': %s", file, strerror(errno));
            PyThreadState_Swap(current_tstate_before_swap);
            continue;
        }
        if (!arkime_python_run_file(fp, file)) {
            LOG("Error loading '%s'", file);
            PyErr_Print();
        }

        // Swap back to the script loader thread's original interpreter state
        PyThreadState_Swap(current_tstate_before_swap);
    }
    loadingThread = -1;

    PyGILState_Release(gstate); // Release GIL acquired at the start of this thread
}
///////////////////////////////////////////////////////////////////////////////
// Arkime Packet
///////////////////////////////////////////////////////////////////////////////
/******************************************************************************/
typedef struct {
    int dummy_value; // Example placeholder for packet-specific data
} ArkimePacketState;
/******************************************************************************/
LOCAL void arkime_python_reader_load_files(int thread)
{
    if (!filesLoaded || filesLoaded->len == 0) {
        return;
    }

    // Acquire the GIL for this thread's initial interpreter (main interpreter)
    PyGILState_STATE gstate = PyGILState_Ensure();

    // Temporarily swap to the target sub-interpreter's state
    PyThreadState* target_tstate = readerThreadState[thread];
    PyThreadState* current_tstate_before_swap = PyThreadState_Swap(target_tstate);

    // A reader thread that starts again registers its callbacks again, in the same order
    cbSeq[0][thread] = 0;
    readerLoading = TRUE;

    for (guint i = 0; i < filesLoaded->len; i++) {
        const gchar *file = g_ptr_array_index(filesLoaded, i);
        FILE *fp = fopen(file, "r");
        if (!fp) {
            LOG("Error opening '%s': %s", file, strerror(errno));
            continue;
        }
        if (!arkime_python_run_file(fp, file)) {
            LOG("Error loading '%s'", file);
            PyErr_Print();
        }

    }
    readerLoading = FALSE;

    // Swap back to the script loader thread's original interpreter state
    PyThreadState_Swap(current_tstate_before_swap);
    PyGILState_Release(gstate); // Release GIL acquired at the start of this thread
}
/******************************************************************************/
// The packet a run_ethernet_cb or run_ip_cb in this reader thread's callback gave to capture,
// like a fragment, it may already be freed or on another thread
LOCAL __thread const ArkimePacket_t *pyTakenPacket;

#define ARKIME_PY_NOT_TAKEN(packet) \
    if ((const ArkimePacket_t *)(packet) == pyTakenPacket) { \
        PyErr_SetString(PyExc_RuntimeError, "The packet was taken by capture, a run_ethernet_cb or run_ip_cb returned DONT_PROCESS_OR_FREE"); \
        return NULL; \
    }

LOCAL PyObject *arkime_python_packet_get(PyObject UNUSED(*self), PyObject *args)
{
    PyObject                    *py_packet_obj;
    const char                  *field;

    if (!PyArg_ParseTuple(args, "Os", &py_packet_obj, &field)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(packet, const ArkimePacket_t, py_packet_obj);
    ARKIME_PY_NOT_TAKEN(packet);

    switch (field[0]) {
    case 'c':
        if (strcmp(field, "copied") == 0) {
            return PyLong_FromUnsignedLong(packet->copied);
        }
        break;
    case 'd':
        if (strcmp(field, "direction") == 0) {
            return PyLong_FromUnsignedLong(packet->direction);
        }
        break;
    case 'e':
        if (strcmp(field, "etherOffset") == 0) {
            return PyLong_FromUnsignedLong(packet->etherOffset);
        }
        break;
    case 'i':
        if (strcmp(field, "ipOffset") == 0) {
            return PyLong_FromUnsignedLong(packet->ipOffset);
        }
        if (strcmp(field, "ipProtocol") == 0) {
            return PyLong_FromUnsignedLong(packet->ipProtocol);
        }
        break;
    case 'm':
        if (strcmp(field, "mProtocol") == 0) {
            return PyLong_FromUnsignedLong(packet->mProtocol);
        }
        break;
    case 'o':
        if (strcmp(field, "outerEtherOffset") == 0) {
            return PyLong_FromUnsignedLong(packet->outerEtherOffset);
        }
        if (strcmp(field, "outerIpOffset") == 0) {
            return PyLong_FromUnsignedLong(packet->outerIpOffset);
        }
        if (strcmp(field, "outerv6") == 0) {
            return PyLong_FromUnsignedLong(packet->outerv6);
        }
        break;
    case 'p':
        if (strcmp(field, "payloadLen") == 0) {
            return PyLong_FromUnsignedLong(packet->payloadLen);
        }
        if (strcmp(field, "payloadOffset") == 0) {
            return PyLong_FromUnsignedLong(packet->payloadOffset);
        }
        if (strcmp(field, "pktlen") == 0) {
            return PyLong_FromUnsignedLong(packet->pktlen);
        }
        break;
    case 'r':
        if (strcmp(field, "readerFilePos") == 0) {
            // A reassembled packet wasn't read from the file, the space holds its fragPackets
            return PyLong_FromUnsignedLong(packet->wasfrag ? 0 : packet->readerFilePos);
        }
        if (strcmp(field, "readerPos") == 0) {
            return PyLong_FromUnsignedLong(packet->readerPos);
        }
        break;
    case 't':
        if (strcmp(field, "tunnel") == 0) {
            return PyLong_FromUnsignedLong(packet->tunnel);
        }
        break;
    case 'v':
        if (strcmp(field, "v6") == 0) {
            return PyLong_FromUnsignedLong(packet->v6);
        }
        if (strcmp(field, "vlan") == 0) {
            return PyLong_FromUnsignedLong(packet->vlan);
        }
        if (strcmp(field, "vni") == 0) {
            return PyLong_FromUnsignedLong(packet->vni);
        }
        break;
    case 'w':
        if (strcmp(field, "wasfrag") == 0) {
            return PyLong_FromUnsignedLong(packet->wasfrag);
        }
        if (strcmp(field, "writerFileNum") == 0) {
            return PyLong_FromUnsignedLong(packet->writerFileNum);
        }
        if (strcmp(field, "writerFilePos") == 0) {
            return PyLong_FromUnsignedLong(packet->writerFilePos);
        }
        break;
    }

    LOG_RATE(60, "Unknown field '%s' in arkime_packet.get()", field);

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_packet_set(PyObject UNUSED(*self), PyObject *args)
{
    PyObject                    *py_packet_obj;
    const char                  *field;
    long long                    value;

    // Signed, so a negative offset is refused instead of wrapping to a huge one that passes the checks
    if (!PyArg_ParseTuple(args, "OsL", &py_packet_obj, &field, &value)) {
        return NULL;
    }

    ARKIME_PY_HANDLE(packet, ArkimePacket_t, py_packet_obj);
    ARKIME_PY_NOT_TAKEN(packet);

    switch (field[0]) {
    case 'e':
        if (strcmp(field, "etherOffset") == 0) {
            // An 11 bit field
            if (value < 0 || value > 0x7ff || value + 14 > packet->pktlen)
                goto outside;
            packet->etherOffset = value;
            Py_RETURN_NONE;
        }
        break;
    // mProtocol is read only. A script can't register a protocol, and the functions of an
    // existing one crash on a packet that wasn't decoded for it.
    case 'o':
        if (strcmp(field, "outerEtherOffset") == 0) {
            // An 11 bit field
            if (value < 0 || value > 0x7ff || value + 14 > packet->pktlen)
                goto outside;
            packet->outerEtherOffset = value;
            Py_RETURN_NONE;
        }
        if (strcmp(field, "outerIpOffset") == 0) {
            // An 11 bit field
            if (value < 0 || value > 0x7ff || value + 20 > packet->pktlen)
                goto outside;
            packet->outerIpOffset = value;
            Py_RETURN_NONE;
        }
        if (strcmp(field, "outerv6") == 0) {
            packet->outerv6 = value;
            Py_RETURN_NONE;
        }
        break;
    case 'p':
        if (strcmp(field, "payloadLen") == 0) {
            if (value < 0 || value > packet->pktlen)
                goto outside;
            packet->payloadLen = value;
            Py_RETURN_NONE;
        }
        if (strcmp(field, "payloadOffset") == 0) {
            if (value < 0 || value > packet->pktlen)
                goto outside;
            packet->payloadOffset = value;
            Py_RETURN_NONE;
        }
        break;
    case 't':
        if (strcmp(field, "tunnel") == 0) {
            packet->tunnel = value;
            Py_RETURN_NONE;
        }
        break;
    case 'v':
        if (strcmp(field, "v6") == 0) {
            packet->v6 = value;
            Py_RETURN_NONE;
        }
        if (strcmp(field, "vlan") == 0) {
            packet->vlan = value;
            Py_RETURN_NONE;
        }
        if (strcmp(field, "vni") == 0) {
            packet->vni = value;
            Py_RETURN_NONE;
        }
        break;
    }

    LOG_RATE(60, "Unknown or read only field '%s' in arkime_packet.set()", field);
    Py_RETURN_NONE;

outside:
    PyErr_Format(PyExc_ValueError, "%s %lld is outside of the %d byte packet", field, value, (int)packet->pktlen);
    return NULL;
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_python_packet_cb(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, void *cbuw)
{
    ArkimePyCbMap_t *map = cbuw;

    // Chunks from the s3/http schemes are processed on the main thread, and so are the packets
    // arkime_packet_frags_flush gives up on when a live capture exits. It has no reader
    // interpreter, so reader callbacks can't run for them. Say so instead of silently skipping.
    if (arkimeReaderThread < 0) {
        LOG_RATE(60, "WARNING - python reader callbacks are not run for packets processed on the main thread (s3/http schemes, unfinished tunnel fragments at exit)");
        return ARKIME_PACKET_DO_PROCESS;
    }

    // The reader interpreter and its callbacks are released by the reader exit hook, which for
    // main loop based readers can run while a dispatch is still pending
    if (!readerThreadState[arkimeReaderThread] || !map->cb[arkimeReaderThread]) {
        return ARKIME_PACKET_DO_PROCESS;
    }

    // A callback that runs inside another, from run_ethernet_cb or run_ip_cb on a nested
    // encapsulation, already has the thread state
    const gboolean nested = PyThreadState_GetUnchecked() != NULL;
    if (!nested)
        PyEval_RestoreThread(readerThreadState[arkimeReaderThread]);

    PyObject *py_callback_obj = map->cb[arkimeReaderThread];
    const ArkimePacket_t *prevTaken = pyTakenPacket;

    PyObject *py_batch_opaque_ptr = PyLong_FromVoidPtr(batch);
    PyObject *py_packet_opaque_ptr = PyLong_FromVoidPtr(packet);
    PyObject *py_packet_memview = PyMemoryView_FromMemory((char *)data, len, PyBUF_READ);

    PyObject *py_args = Py_BuildValue("(OOOi)", py_batch_opaque_ptr, py_packet_opaque_ptr, py_packet_memview, len);

    if (!py_args) {
        PyErr_Print();
        LOGEXIT("Error building arguments tuple for Python callback");
    }

    PyObject *result = PyObject_CallObject(py_callback_obj, py_args);
    int r = 0;
    if (result == NULL) {
        PyErr_Print(); // Print any unhandled Python exceptions from the callback
        LOG("Error calling Python callback function from C");
    } else {
        if (PyLong_Check(result)) {
            // The return code indexes the packet stats, so it has to be one of the arkime_packet ones
            const long rc = PyLong_AsLong(result);
            if (rc == -1 && PyErr_Occurred())
                PyErr_Clear();
            if (rc < 0 || rc >= ARKIME_PACKET_MAX)
                LOG_RATE(60, "ERROR - Python packet callback returned %ld which isn't an arkime_packet return code, using DO_PROCESS", rc);
            else
                r = rc;
        }
        Py_DECREF(result); // Decrement reference count of the Python result object
    }

    Py_XDECREF(py_args);
    Py_XDECREF(py_batch_opaque_ptr);
    Py_XDECREF(py_packet_opaque_ptr);
    arkime_python_view_done(py_packet_memview);
    Py_XDECREF(py_packet_memview);

    if (!nested)
        PyEval_SaveThread();

    if (pyTakenPacket == packet) {
        // A nested run gave the packet to capture, like a fragment, whatever the script returned
        r = ARKIME_PACKET_DONT_PROCESS_OR_FREE;
    } else if (r == ARKIME_PACKET_DONT_PROCESS_OR_FREE) {
        // Nothing took the packet, so it still has to be freed
        LOG_RATE(60, "ERROR - Python packet callback returned DONT_PROCESS_OR_FREE for a packet no run_ethernet_cb or run_ip_cb took, using DONT_PROCESS");
        r = ARKIME_PACKET_DONT_PROCESS;
    } else if (r == ARKIME_PACKET_DO_PROCESS && !arkime_packet_offsets_valid(packet)) {
        // What the callback set is about to be used to read the packet
        LOG_RATE(60, "ERROR - Python packet callback left the packet's offsets outside of its %u bytes, marking corrupt", packet->pktlen);
        r = ARKIME_PACKET_CORRUPT;
    }
    pyTakenPacket = prevTaken;
    return r;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_set_ethernet_cb(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    int       type;
    PyObject *py_callback_obj;

    // i: type
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "iO", &type, &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }

    if (type < 0 || type > 0xffff) {
        PyErr_SetString(PyExc_ValueError, "Invalid type.");
        return NULL;
    }

    // Every interpreter checks the arguments, only the reader ones register
    if (arkimeReaderThread == -1) {
        Py_RETURN_NONE;
    }

    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(":ethernet_cb", py_callback_obj, FALSE);

    if (map)
        arkime_packet_set_ethernet_cb2(type, arkime_python_packet_cb, map);

    Py_RETURN_NONE;
}
/******************************************************************************/
LOCAL PyObject *arkime_python_set_ip_cb(PyObject UNUSED(*self), PyObject *args)
{
    // After start up only the calling thread would have the callback, the others would call NULL
    if (!arkime_python_loading()) {
        PyErr_SetString(PyExc_RuntimeError, "Callbacks can only be registered at start up.");
        return NULL;
    }

    int       type;
    PyObject *py_callback_obj;

    // i: type
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "iO", &type, &py_callback_obj)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        return NULL;
    }

    if (type < 0 || type > ARKIME_IPPROTO_MAX - 1) {
        PyErr_SetString(PyExc_ValueError, "Invalid type.");
        return NULL;
    }

    // Every interpreter checks the arguments, only the reader ones register
    if (arkimeReaderThread == -1) {
        Py_RETURN_NONE;
    }

    Py_INCREF(py_callback_obj);

    ArkimePyCbMap_t *map = arkime_python_save_callback(":ip_cb", py_callback_obj, FALSE);

    if (map)
        arkime_packet_set_ip_cb2(type, arkime_python_packet_cb, map);

    Py_RETURN_NONE;
}

/******************************************************************************/
LOCAL PyObject *arkime_python_run_ethernet_cb(PyObject UNUSED(*self), PyObject *args)
{
    PyObject   *py_batch_obj;
    PyObject   *py_packet_obj;
    PyObject   *py_packet_memview;
    int         type;
    const char *str;

    if (!PyArg_ParseTuple(args, "OOOis",  &py_batch_obj, &py_packet_obj, &py_packet_memview, &type, &str)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    ARKIME_PY_HANDLE(batch, ArkimePacketBatch_t, py_batch_obj);
    ARKIME_PY_HANDLE(packet, ArkimePacket_t, py_packet_obj);
    ARKIME_PY_NOT_TAKEN(packet);

    Py_buffer py_data_buf;
    if (PyObject_GetBuffer(py_packet_memview, &py_data_buf, PyBUF_SIMPLE) == -1) {
        // The TypeError is already set
        return NULL;
    }

    // The offsets saved for the packet are from where it starts, so it has to be the
    // callback's packetBytes or a slice of it and not a copy
    if ((uint8_t *)py_data_buf.buf < packet->pkt || (uint8_t *)py_data_buf.buf + py_data_buf.len > packet->pkt + packet->pktlen) {
        PyBuffer_Release(&py_data_buf);
        PyErr_SetString(PyExc_ValueError, "packetBytes must be the callback's packetBytes or a slice of it.");
        return NULL;
    }

    ArkimePacketRC result = arkime_packet_run_ethernet_cb(batch, packet, py_data_buf.buf, py_data_buf.len, type, str);
    if (result == ARKIME_PACKET_DONT_PROCESS_OR_FREE)
        pyTakenPacket = packet;

    PyBuffer_Release(&py_data_buf);
    return PyLong_FromLong(result);
}

/******************************************************************************/
LOCAL PyObject *arkime_python_run_ip_cb(PyObject UNUSED(*self), PyObject *args)
{
    PyObject   *py_batch_obj;
    PyObject   *py_packet_obj;
    PyObject   *py_packet_memview;
    int         type;
    const char *str;

    if (!PyArg_ParseTuple(args, "OOOis",  &py_batch_obj, &py_packet_obj, &py_packet_memview, &type, &str)) {
        // PyArg_ParseTuple sets an appropriate Python exception on failure
        return NULL;
    }

    ARKIME_PY_HANDLE(batch, ArkimePacketBatch_t, py_batch_obj);
    ARKIME_PY_HANDLE(packet, ArkimePacket_t, py_packet_obj);
    ARKIME_PY_NOT_TAKEN(packet);

    Py_buffer py_data_buf;
    if (PyObject_GetBuffer(py_packet_memview, &py_data_buf, PyBUF_SIMPLE) == -1) {
        // The TypeError is already set
        return NULL;
    }

    // The offsets saved for the packet are from where it starts, so it has to be the
    // callback's packetBytes or a slice of it and not a copy
    if ((uint8_t *)py_data_buf.buf < packet->pkt || (uint8_t *)py_data_buf.buf + py_data_buf.len > packet->pkt + packet->pktlen) {
        PyBuffer_Release(&py_data_buf);
        PyErr_SetString(PyExc_ValueError, "packetBytes must be the callback's packetBytes or a slice of it.");
        return NULL;
    }

    ArkimePacketRC result = arkime_packet_run_ip_cb(batch, packet, py_data_buf.buf, py_data_buf.len, type, str);
    if (result == ARKIME_PACKET_DONT_PROCESS_OR_FREE)
        pyTakenPacket = packet;

    PyBuffer_Release(&py_data_buf);
    return PyLong_FromLong(result);
}
/******************************************************************************/
LOCAL PyMethodDef arkime_packet_methods[] = {
    { "get", arkime_python_packet_get, METH_VARARGS, NULL },
    { "set", arkime_python_packet_set, METH_VARARGS, NULL },
    { "run_ethernet_cb", arkime_python_run_ethernet_cb, METH_VARARGS, NULL },
    { "run_ip_cb", arkime_python_run_ip_cb, METH_VARARGS, NULL },
    { "set_ethernet_cb", arkime_python_set_ethernet_cb, METH_VARARGS, NULL },
    { "set_ip_cb", arkime_python_set_ip_cb, METH_VARARGS, NULL },
    {NULL, NULL, 0, NULL} // Sentinel
};
/******************************************************************************/
LOCAL struct PyModuleDef arkime_packet_module = {
    PyModuleDef_HEAD_INIT,
    "arkime_packet", // name of module (lowercase with underscore)
    NULL,            // module documentation, may be NULL
    sizeof(ArkimePacketState), // m_size: Size of per-interpreter state for this module
    arkime_packet_methods,
    NULL,     // m_slots
    NULL,     // m_traverse
    NULL,     // m_clear
    NULL      // m_free
};
///////////////////////////////////////////////////////////////////////////////
// Arkime Http
///////////////////////////////////////////////////////////////////////////////
/******************************************************************************/
typedef struct {
    int dummy_value;
} ArkimeHttpState;

typedef struct {
    PyObject *callback;
    int       thread;
    int       code;
    uint8_t  *data;
    int       len;
} ArkimePyHttp_t;
/******************************************************************************/
LOCAL PyObject *arkime_python_http_create_server(PyObject UNUSED(*self), PyObject *args)
{
    const char *hostports;
    int         maxConns;
    int         maxRequests;

    // s: hostports
    // i: maxConns
    // i: maxRequests
    if (!PyArg_ParseTuple(args, "sii", &hostports, &maxConns, &maxRequests)) {
        return NULL;
    }

    // arkime_http_create_server exits capture when there isn't a single endpoint
    const char *h = hostports;
    while (*h == ',' || g_ascii_isspace(*h))
        h++;
    if (!*h) {
        PyErr_SetString(PyExc_ValueError, "hostports doesn't have an endpoint");
        return NULL;
    }

    // Scripts are also loaded into the reader interpreters, which can't make requests, so they get no server
    if (arkimeReaderThread >= 0)
        return PyLong_FromLong(0);

    void *server = arkime_http_create_server(hostports, maxConns, maxRequests, 0);
    arkime_http_set_dont_free_response(server);
    return PyLong_FromVoidPtr(server);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_http_free_server(PyObject UNUSED(*self), PyObject *args)
{
    PyObject *py_server_obj;

    if (!PyArg_ParseTuple(args, "O", &py_server_obj)) {
        return NULL;
    }

    // A reader interpreter's server is 0, there is nothing to free
    if (arkimeReaderThread >= 0 && PyLong_Check(py_server_obj) && PyLong_AsLong(py_server_obj) == 0)
        Py_RETURN_NONE;

    // Frees on the main thread after the requests still using it finish, and a second free is logged
    ARKIME_PY_HANDLE(server, void, py_server_obj);
    arkime_http_free_server(server);
    Py_RETURN_NONE;
}
/******************************************************************************/
// Runs on the packet thread that made the request
LOCAL void arkime_python_http_response_cb_process(ArkimeSession_t UNUSED(*session), gpointer uw1, gpointer UNUSED(uw2))
{
    ArkimePyHttp_t *info = uw1;

    // The interpreter that owns the callback is gone when capture is exiting
    if (packetThreadState[info->thread]) {
        PyEval_RestoreThread(packetThreadState[info->thread]);

        PyObject *py_data = PyBytes_FromStringAndSize((char *)info->data, info->data ? info->len : 0);
        PyObject *result = py_data ? PyObject_CallFunction(info->callback, "iO", info->code, py_data) : NULL;
        if (result == NULL) {
            PyErr_Print(); // Print any unhandled Python exceptions from the callback
            LOG("Error calling Python http response callback function from C");
        } else {
            Py_DECREF(result);
        }

        Py_XDECREF(py_data);
        Py_DECREF(info->callback);

        PyEval_SaveThread();
    }

    arkime_http_free_response(info->data);
    ARKIME_TYPE_FREE(ArkimePyHttp_t, info);
}
/******************************************************************************/
LOCAL void arkime_python_http_response_cb(int code, uint8_t *data, int len, gpointer uw)
{
    ArkimePyHttp_t *info = uw;
    info->code = code;
    info->data = data;
    info->len = len;

    // Need to get http data off main thread into the packet thread
    arkime_session_add_cmd_thread(info->thread, info, NULL, arkime_python_http_response_cb_process);
}
/******************************************************************************/
LOCAL PyObject *arkime_python_http_request(PyObject UNUSED(*self), PyObject *args)
{
    PyObject   *py_server_obj;
    const char *method;
    const char *path;
    Py_buffer   py_data_buf;
    PyObject   *py_callback_obj;

    // O: server
    // s: method
    // s: path
    // z*: data (str, bytes like or None)
    // O: py_callback_obj (Python object -> C PyObject*)
    if (!PyArg_ParseTuple(args, "Ossz*O", &py_server_obj, &method, &path, &py_data_buf, &py_callback_obj)) {
        return NULL;
    }

    // The response is delivered on the packet thread that owns this interpreter.
    // Scripts are also loaded into the reader interpreters, which have none.
    const int thread = arkimePacketThread >= 0 ? arkimePacketThread : loadingThread;
    if (thread < 0) {
        PyBuffer_Release(&py_data_buf);
        Py_RETURN_FALSE;
    }

    void *server = PyLong_AsVoidPtr(py_server_obj);
    if (server == NULL) {
        if (!PyErr_Occurred())
            PyErr_SetString(PyExc_ValueError, "Invalid Arkime handle");
        PyBuffer_Release(&py_data_buf);
        return NULL;
    }

    if (!PyCallable_Check(py_callback_obj)) {
        PyErr_SetString(PyExc_TypeError, "Callback must be a callable Python object.");
        PyBuffer_Release(&py_data_buf);
        return NULL;
    }

    char *data = NULL;
    const int data_len = py_data_buf.buf ? py_data_buf.len : 0;
    if (data_len > 0) {
        data = arkime_http_get_buffer(data_len);
        memcpy(data, py_data_buf.buf, data_len);
    }
    PyBuffer_Release(&py_data_buf);

    ArkimePyHttp_t *info = ARKIME_TYPE_ALLOC0(ArkimePyHttp_t);
    info->callback = py_callback_obj;
    info->thread = thread;
    Py_INCREF(py_callback_obj);

    // arkime_http_send returns 0 on success, non-zero when dropped
    if (arkime_http_send(server, method, path, -1, data, data_len, NULL, FALSE, arkime_python_http_response_cb, info) != 0) {
        // Request dropped, the callback will never fire
        Py_DECREF(py_callback_obj);
        ARKIME_TYPE_FREE(ArkimePyHttp_t, info);
        Py_RETURN_FALSE;
    }

    Py_RETURN_TRUE;
}
/******************************************************************************/
LOCAL PyMethodDef arkime_http_methods[] = {
    { "create_server", arkime_python_http_create_server, METH_VARARGS, NULL },
    { "free_server", arkime_python_http_free_server, METH_VARARGS, NULL },
    { "request", arkime_python_http_request, METH_VARARGS, NULL },
    {NULL, NULL, 0, NULL} // Sentinel
};
/******************************************************************************/
LOCAL struct PyModuleDef arkime_http_module = {
    PyModuleDef_HEAD_INIT,
    "arkime_http", // name of module (lowercase with underscore)
    NULL,            // module documentation, may be NULL
    sizeof(ArkimeHttpState), // m_size: Size of per-interpreter state for this module
    arkime_http_methods,
    NULL,     // m_slots
    NULL,     // m_traverse
    NULL,     // m_clear
    NULL      // m_free
};
///////////////////////////////////////////////////////////////////////////////
// Common
///////////////////////////////////////////////////////////////////////////////
/******************************************************************************/
LOCAL int arkime_python_pp_load(const char *path)
{
    arkime_python_packet_load_file(path);
    if (!filesLoaded) {
        filesLoaded = g_ptr_array_new_with_free_func(g_free);
    }
    g_ptr_array_add(filesLoaded, g_strdup(path));
    return 0;
}
/******************************************************************************/
LOCAL int readerThreads;
LOCAL ARKIME_LOCK_DEFINE(interpLock);

LOCAL void arkime_python_thread_init(PyThreadState **threadState)
{
    PyInterpreterConfig pconfig = _PyInterpreterConfig_INIT;

    // Serialize sub-interpreter creation - Py_NewInterpreterFromConfig requires the GIL
    ARKIME_LOCK(interpLock);
    PyEval_RestoreThread(mainThreadState);
    PyStatus status = Py_NewInterpreterFromConfig(threadState, &pconfig);
    ARKIME_UNLOCK(interpLock);
    if (PyStatus_Exception(status)) {
        LOGEXIT("Error creating new Python interpreter from config: %s",
                status.err_msg ? status.err_msg : "Unknown error");
    }

    PyObject *p_arkime_module_obj = PyModule_Create(&arkime_module);
    if (!p_arkime_module_obj) {
        PyErr_Print();
        LOGEXIT("Failed to create arkime module for sub-interpreter.");
    }

    PyObject *p_arkime_session_module_obj = PyModule_Create(&arkime_session_module);
    if (!p_arkime_session_module_obj) {
        PyErr_Print();
        LOGEXIT("Failed to create arkime_session module for sub-interpreter.");
    }

    PyObject *p_arkime_packet_module_obj = PyModule_Create(&arkime_packet_module);
    if (!p_arkime_packet_module_obj) {
        PyErr_Print();
        LOGEXIT("Failed to create arkime_packet module for sub-interpreter.");
    }

    PyObject *p_arkime_http_module_obj = PyModule_Create(&arkime_http_module);
    if (!p_arkime_http_module_obj) {
        PyErr_Print();
        LOGEXIT("Failed to create arkime_http module for sub-interpreter.");
    }

    // Get the sub-interpreter's module dictionary (sys.modules)
    PyObject* sys_modules = PyImport_GetModuleDict();
    if (!sys_modules) {
        PyErr_Print();
        LOGEXIT("Failed to get sys.modules for sub-interpreter.");
    }

    if (PyDict_SetItemString(sys_modules, "arkime", p_arkime_module_obj) < 0) {
        PyErr_Print();
        LOGEXIT("Failed to add arkime module to sys.modules.\n");
    }

    if (PyDict_SetItemString(sys_modules, "arkime_session", p_arkime_session_module_obj) < 0) {
        PyErr_Print();
        LOGEXIT("Failed to add arkime_session module to sys.modules.\n");
    }

    if (PyDict_SetItemString(sys_modules, "arkime_packet", p_arkime_packet_module_obj) < 0) {
        PyErr_Print();
        LOGEXIT("Failed to add arkime_packet module to sys.modules.\n");
    }

    if (PyDict_SetItemString(sys_modules, "arkime_http", p_arkime_http_module_obj) < 0) {
        PyErr_Print();
        LOGEXIT("Failed to add arkime_http module to sys.modules.\n");
    }

    if (!PyDict_GetItemString(sys_modules, "arkime")) {
        LOGEXIT("C Debug: 'arkime' module NOT found in sys.modules after insertion.");
    }

    if (!PyDict_GetItemString(sys_modules, "arkime_session")) {
        LOGEXIT("C Debug: 'arkime_session' module NOT found in sys.modules after insertion.");
    }

    if (!PyDict_GetItemString(sys_modules, "arkime_packet")) {
        LOGEXIT("C Debug: 'arkime_packet' module NOT found in sys.modules after insertion.");
    }

    // Add constants before decrementing references
    PyModule_AddStringConstant(p_arkime_module_obj, "VERSION", VERSION);
    PyModule_AddStringConstant(p_arkime_module_obj, "CONFIG_PREFIX", CONFIG_PREFIX);
    PyModule_AddIntConstant(p_arkime_module_obj, "API_VERSION", ARKIME_API_VERSION);
    PyModule_AddIntConstant(p_arkime_module_obj, "PORT_UDP_SRC", ARKIME_PARSERS_PORT_UDP_SRC);
    PyModule_AddIntConstant(p_arkime_module_obj, "PORT_UDP_DST", ARKIME_PARSERS_PORT_UDP_DST);
    PyModule_AddIntConstant(p_arkime_module_obj, "PORT_TCP_SRC", ARKIME_PARSERS_PORT_TCP_SRC);
    PyModule_AddIntConstant(p_arkime_module_obj, "PORT_TCP_DST", ARKIME_PARSERS_PORT_TCP_DST);
    PyModule_AddIntConstant(p_arkime_module_obj, "PORT_SCTP_SRC", ARKIME_PARSERS_PORT_SCTP_SRC);
    PyModule_AddIntConstant(p_arkime_module_obj, "PORT_SCTP_DST", ARKIME_PARSERS_PORT_SCTP_DST);

    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_MESSAGE_BEGIN", ARKIME_PY_HTTP_MESSAGE_BEGIN);
    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_URL", ARKIME_PY_HTTP_URL);
    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_HEADER_FIELD", ARKIME_PY_HTTP_HEADER_FIELD);
    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_HEADER_FIELD_RAW", ARKIME_PY_HTTP_HEADER_FIELD_RAW);
    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_HEADER_VALUE", ARKIME_PY_HTTP_HEADER_VALUE);
    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_HEADERS_COMPLETE", ARKIME_PY_HTTP_HEADERS_COMPLETE);
    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_BODY", ARKIME_PY_HTTP_BODY);
    PyModule_AddIntConstant(p_arkime_module_obj, "HTTP_MESSAGE_COMPLETE", ARKIME_PY_HTTP_MESSAGE_COMPLETE);

    PyModule_AddIntConstant(p_arkime_packet_module_obj, "DO_PROCESS", ARKIME_PACKET_DO_PROCESS);
    PyModule_AddIntConstant(p_arkime_packet_module_obj, "CORRUPT", ARKIME_PACKET_CORRUPT);
    PyModule_AddIntConstant(p_arkime_packet_module_obj, "UNKNOWN_ETHER", ARKIME_PACKET_UNKNOWN_ETHER);
    PyModule_AddIntConstant(p_arkime_packet_module_obj, "UNKNOWN_IP", ARKIME_PACKET_UNKNOWN_IP);
    PyModule_AddIntConstant(p_arkime_packet_module_obj, "DONT_PROCESS", ARKIME_PACKET_DONT_PROCESS);
    PyModule_AddIntConstant(p_arkime_packet_module_obj, "DONT_PROCESS_OR_FREE", ARKIME_PACKET_DONT_PROCESS_OR_FREE);

    // Decrement our local references now that sys.modules owns them
    Py_DECREF(p_arkime_module_obj);
    Py_DECREF(p_arkime_session_module_obj);
    Py_DECREF(p_arkime_packet_module_obj);
    Py_DECREF(p_arkime_http_module_obj);
    // Note: sys_modules is a borrowed reference from PyImport_GetModuleDict(), do NOT Py_DECREF it

    PyEval_SaveThread();
}
/******************************************************************************/
LOCAL uint32_t arkime_python_packet_thread_init(int thread, void UNUSED(*uw), void UNUSED(*cbuw))
{
    if (disablePython) {
        return 0;
    }

    arkime_python_thread_init(&packetThreadState[thread]);

    return 0;
}
/******************************************************************************/
LOCAL uint32_t arkime_python_packet_thread_exit(int thread, void UNUSED(*uw), void UNUSED(*cbuw))
{
    if (disablePython || !packetThreadState[thread]) {
        return 0;
    }

    if (config.debug)
        LOG("Exiting Python interpreter for thread %d.", thread);
    PyEval_RestoreThread(packetThreadState[thread]);
    arkime_python_release_callbacks_for_thread(thread, TRUE);
    Py_EndInterpreter(packetThreadState[thread]);
    packetThreadState[thread] = NULL;
    return 0;
}
/******************************************************************************/
LOCAL uint32_t arkime_python_reader_thread_init(int thread, void UNUSED(*uw), void UNUSED(*cbuw))
{
    if (disablePython) {
        return 0;
    }

    arkimeReaderThread = thread;
    ARKIME_THREAD_INCR(readerThreads);
    arkime_python_thread_init(&readerThreadState[thread]);
    arkime_python_reader_load_files(thread);

    return 0;
}
/******************************************************************************/
LOCAL uint32_t arkime_python_reader_thread_exit(int thread, void UNUSED(*uw), void UNUSED(*cbuw))
{
    if (disablePython || !readerThreadState[thread]) {
        return 0;
    }

    if (config.debug)
        LOG("Exiting Python interpreter for thread %d.", thread);
    PyEval_RestoreThread(readerThreadState[thread]);
    arkime_python_release_callbacks_for_thread(thread, FALSE);
    Py_EndInterpreter(readerThreadState[thread]);
    readerThreadState[thread] = NULL;
    ARKIME_THREAD_DECR(readerThreads);
    return 0;
}
/******************************************************************************/
// Keep the main loop running until the readers have ended their interpreters,
// some readers need it to finish outstanding http requests.
// Don't wait forever though, a reader that never reaches its exit hook would
// otherwise block the writer exit and leave pcap files unfinished.
#define PYTHON_READER_WAIT_SECS 10
LOCAL int arkime_python_reader_outstanding()
{
    LOCAL int ticks; // arkime_quit_gfunc runs every 100ms

    int outstanding = ARKIME_THREAD_ATOMIC_LOAD_RELAXED(readerThreads);
    if (!outstanding) {
        return 0;
    }

    if (ticks < PYTHON_READER_WAIT_SECS * 10) {
        ticks++;
        return outstanding;
    }

    if (ticks == PYTHON_READER_WAIT_SECS * 10) {
        ticks++;
        LOG("WARNING - %d python reader interpreter(s) still running after %d seconds, continuing shutdown without them", outstanding, PYTHON_READER_WAIT_SECS);
    }
    return 0;
}
/******************************************************************************/
LOCAL int arkime_python_disabled_load(const char *path)
{
    LOG("WARNING - Not loading %s, Python is off, set disablePython=false", path);
    return 1;
}
/******************************************************************************/
void arkime_python_init()
{
    disablePython = arkime_config_boolean(NULL, "disablePython", TRUE);

    if (disablePython) {
        arkime_register_load_extension(".py", arkime_python_disabled_load);
        return;
    }

    Py_InitializeEx(0);
    if (!Py_IsInitialized())
        LOGEXIT("Failed to initialize Python interpreter.\n");

    mainThreadState = PyEval_SaveThread();

    arkime_register_load_extension(".py", arkime_python_pp_load);

    arkimePyCbMap = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, arkime_python_cb_map_free);
    pyEventSubs = g_ptr_array_new_with_free_func(arkime_python_event_sub_free);

    arkime_add_named_func("arkime_packet_thread_init", arkime_python_packet_thread_init, NULL);
    arkime_add_named_func("arkime_packet_thread_exit", arkime_python_packet_thread_exit, NULL);

    arkime_add_named_func("arkime_reader_thread_init", arkime_python_reader_thread_init, NULL);
    arkime_add_named_func("arkime_reader_thread_exit", arkime_python_reader_thread_exit, NULL);

    arkime_add_can_quit(arkime_python_reader_outstanding, "python reader threads");
}
/******************************************************************************/
void arkime_python_exit()
{
    if (disablePython) {
        return;
    }

    // Packet threads were joined in arkime_packet_exit and reader interpreters
    // were waited for with a can quit, so every sub-interpreter should have ended.
    // Verify since Py_FinalizeEx aborts if one is still alive, and the callback
    // map free would decref objects owned by a live interpreter.
    int live = 0;
    for (int t = 0; t < ARKIME_MAX_PACKET_THREADS; t++) {
        if (packetThreadState[t])
            live++;
    }
    for (int t = 0; t < MAX_INTERFACES * MAX_THREADS_PER_INTERFACE; t++) {
        if (readerThreadState[t])
            live++;
    }
    if (live) {
        LOG("WARNING - %d python sub-interpreter(s) still running, skipping python finalization", live);
        return;
    }

    if (config.debug)
        LOG("Exiting Python");

    // Clean up the callback map - the PyObjects have already been decref'd in thread exit
    if (arkimePyCbMap) {
        g_hash_table_destroy(arkimePyCbMap);
        arkimePyCbMap = NULL;
    }

    if (pyEventSubs) {
        g_ptr_array_free(pyEventSubs, TRUE);
        pyEventSubs = NULL;
    }

    // Clean up filesLoaded
    if (filesLoaded) {
        g_ptr_array_free(filesLoaded, TRUE);
        filesLoaded = NULL;
    }

    PyEval_RestoreThread(mainThreadState);
    Py_FinalizeEx();
}
#endif
