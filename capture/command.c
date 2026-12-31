/******************************************************************************/
/* command.c
 *
 * Copyright 2024 All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <inttypes.h>
#include <sys/stat.h>
#include "gio/gio.h"
#include "glib-object.h"
#include "arkime.h"
extern ArkimeConfig_t        config;

typedef struct {
    char                    *name;
    ArkimeCommandFunc        func;
    char                    *help;
    GPtrArray               *options;
} Command_t;

LOCAL int         maxCommandLen = 0;
LOCAL GPtrArray  *commandsArray;
LOCAL gboolean    commandsArraySorted = FALSE;
LOCAL GHashTable *commandsHash;

typedef struct {
    GSocket                *socket;
    char                    data[2048];
    uint32_t                len;
    int                     readWatch;
    int                     refs;
    gboolean                sendFailed;
} CommandClient_t;

#define MAX_INDENT 40

LOCAL void arkime_command_exit(int argc, char **argv, gpointer cc);

/******************************************************************************/
LOCAL void arkime_command_client_free(CommandClient_t *cc)
{
    g_source_remove(cc->readWatch);
    arkime_command_client_decref(cc);
}
/******************************************************************************/
LOCAL gboolean arkime_command_run(const char *line, gpointer cc)
{
    gint    argcp;
    gchar **argvp = NULL;
    GError *error = NULL;

    if (!g_shell_parse_argv(line, &argcp, &argvp, &error)) {
        g_clear_error(&error);
        arkime_command_respond(cc, "No command sent\n", -1);
        return TRUE;
    }

    Command_t *cmd = g_hash_table_lookup(commandsHash, argvp[0]);
    if (cmd) {
        cmd->func(argcp, argvp, cc);
    } else {
        char msg[1024];
        snprintf(msg, sizeof(msg), "Unknown command %s\n", argvp[0]);
        arkime_command_respond(cc, msg, -1);
    }
    gboolean isExit = cmd && cmd->func == arkime_command_exit;
    g_strfreev(argvp);
    return !isExit;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL gboolean arkime_command_data_read_cb(gint UNUSED(fd), GIOCondition cond, gpointer data)
{
    CommandClient_t *cc = (CommandClient_t *)data;
    // LOG("fd: %d cond: %x data: %p", fd, cond, data);

    GError              *error = 0;

    int len = g_socket_receive(cc->socket, cc->data + cc->len, sizeof(cc->data) - cc->len, NULL, &error);

    if (error || cond & (G_IO_HUP | G_IO_ERR) || len <= 0) {
        if (error) {
            LOG("ERROR - Receive Error: %s", arkime_gerror_message(error));
            g_error_free(error);
        }
        arkime_command_client_free(cc);
        return FALSE;
    }
    cc->len += len;

    if (cc->len >= (int)sizeof(cc->data) && !memchr(cc->data, '\n', cc->len)) {
        arkime_command_respond(cc, "ERROR: command too long\n", -1);
        arkime_command_client_free(cc);
        return FALSE;
    }

    while (1) {
        char *pos = memchr(cc->data, '\n', cc->len);
        if (!pos)
            break;
        *pos = 0;
        if (!arkime_command_run(cc->data, cc))
            return FALSE;
        memmove(cc->data, pos + 1, cc->len - (pos - cc->data + 1));
        cc->len -= pos - cc->data + 1;
    }

    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_command_server_read_cb(gint UNUSED(fd), GIOCondition UNUSED(cond), gpointer data)
{
    GError                   *error = NULL;

    // LOG("fd: %d cond: %x data: %p", fd, cond, data);

    GSocket *client = g_socket_accept((GSocket *)data, NULL, &error);
    if (!client || error) {
        if (error) {
            LOG("ERROR - Error accepting command: %s", arkime_gerror_message(error));
            g_error_free(error);
        } else {
            LOG("ERROR - Error accepting command");
        }
        return TRUE;
    }

    // Sends block the main thread, so give up on a client that stops reading
    g_socket_set_timeout(client, 5);

    CommandClient_t *cc = ARKIME_TYPE_ALLOC0(CommandClient_t);
    cc->socket = client;
    cc->refs = 1;

    int cfd = g_socket_get_fd(client);
    cc->readWatch = arkime_watch_fd(cfd, ARKIME_GIO_READ_COND, arkime_command_data_read_cb, cc);
    return TRUE;
}
/******************************************************************************/
LOCAL void arkime_command_free(gpointer data)
{
    Command_t *cmd = (Command_t *)data;

    g_free(cmd->name);
    g_free(cmd->help);
    ARKIME_TYPE_FREE(Command_t, cmd);
}
/******************************************************************************/
void arkime_command_register(const char *name, ArkimeCommandFunc func, const char *help)
{
    if (!config.commandSocket && !config.commandList) {
        return;
    }

    if (!commandsHash) {
        commandsHash = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, arkime_command_free);
        commandsArray = g_ptr_array_new();
    }

    if (g_hash_table_contains(commandsHash, name)) {
        LOG("WARNING - Command '%s' already registered, ignoring duplicate", name);
        return;
    }

    Command_t *cmd = ARKIME_TYPE_ALLOC0(Command_t);
    cmd->name = g_strdup(name);
    cmd->func = func;
    cmd->help = g_strdup(help);
    g_hash_table_insert(commandsHash, cmd->name, cmd);
    maxCommandLen = MIN(MAX_INDENT, MAX(maxCommandLen, (int)strlen(name)));
    g_ptr_array_add(commandsArray, cmd);
    commandsArraySorted = FALSE;
}
/******************************************************************************/
void arkime_command_register_opts(const char *name, ArkimeCommandFunc func, const char *help, ...)
{
    if (!config.commandSocket && !config.commandList) {
        return;
    }

    if (!commandsHash) {
        commandsHash = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, arkime_command_free);
        commandsArray = g_ptr_array_new();
    }

    if (g_hash_table_contains(commandsHash, name)) {
        LOG("WARNING - Command '%s' already registered, ignoring duplicate", name);
        return;
    }

    Command_t *cmd = ARKIME_TYPE_ALLOC0(Command_t);
    cmd->name = g_strdup(name);
    cmd->func = func;
    cmd->help = g_strdup(help);
    g_hash_table_insert(commandsHash, cmd->name, cmd);
    maxCommandLen = MIN(MAX_INDENT, MAX(maxCommandLen, (int)strlen(name)));
    g_ptr_array_add(commandsArray, cmd);
    commandsArraySorted = FALSE;

    va_list  args;
    va_start(args, help);
    while (1) {
        const char *o = va_arg(args, char *);
        if (!o)
            break;
        maxCommandLen = MIN(MAX_INDENT, MAX(maxCommandLen, (int)strlen(o) + 2));

        const char *h = va_arg(args, char *);
        if (!h)
            break;
        if (!cmd->options) {
            cmd->options = g_ptr_array_new();
        }
        g_ptr_array_add(cmd->options, (gpointer)g_strdup(o));
        g_ptr_array_add(cmd->options, (gpointer)g_strdup(h));
    }
    va_end(args);
}
/******************************************************************************/
void arkime_command_respond(gpointer cc, const char *data, int len)
{
    CommandClient_t *client = (CommandClient_t *)cc;
    GError *error = NULL;

    if (len == -1) {
        len = strlen(data);
    }

    if (!cc) {
        LOG("%.*s", len, data);
        return;
    }

    // Already shut down, don't log an error for every queued command
    if (client->sendFailed)
        return;

    // Large responses can exceed the socket buffer, so loop over partial sends
    // instead of silently truncating. Each send waits at most the socket timeout.
    while (len > 0) {
        gssize sent = g_socket_send(client->socket, data, len, NULL, &error);
        if (sent < 0) {
            LOG("ERROR - Sending response: %s", arkime_gerror_message(error));
            g_clear_error(&error);
            // Shut down so a half sent response can't misframe later replies, the read watch then frees the client
            g_socket_shutdown(client->socket, TRUE, TRUE, NULL);
            client->sendFailed = TRUE;
            return;
        }
        data += sent;
        len -= sent;
    }
}
/******************************************************************************/
void arkime_command_client_incref(void *vcc)
{
    CommandClient_t *cc = (CommandClient_t *)vcc;
    ARKIME_THREAD_INCR(cc->refs);
}
/******************************************************************************/
void arkime_command_client_decref(void *vcc)
{
    CommandClient_t *cc = (CommandClient_t *)vcc;
    int newrefs = ARKIME_THREAD_DECRNEW(cc->refs);
    if (newrefs == 0) {
        g_object_unref(cc->socket);
        ARKIME_TYPE_FREE(CommandClient_t, cc);
    }
}
/******************************************************************************/
typedef struct {
    CommandClient_t    *client;
    char               *filename;
    uint64_t            bytes;
    uint64_t            packets;
    gboolean            isError;
} FileNotification_t;

LOCAL gboolean arkime_command_notify_idle_cb(gpointer data)
{
    FileNotification_t *fn = (FileNotification_t *)data;
    char *msg;
    GError *error = NULL;

    // The client reads a record a line
    char *filename = arkime_escape_control(fn->filename);
    if (fn->isError) {
        msg = g_strdup_printf("file-error filename=%s\n", filename);
    } else {
        msg = g_strdup_printf("file-done filename=%s packets=%" PRIu64 " bytes=%" PRIu64 "\n",
                              filename, fn->packets, fn->bytes);
    }
    g_free(filename);

    if (g_socket_send(fn->client->socket, msg, strlen(msg), NULL, &error) < 0) {
        if (config.debug)
            LOG("DEBUG - Notification send failed (client disconnected?): %s", arkime_gerror_message(error));
        g_clear_error(&error);
    }
    g_free(msg);

    arkime_command_client_decref(fn->client);
    g_free(fn->filename);
    ARKIME_TYPE_FREE(FileNotification_t, fn);
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
void arkime_command_notify_file_done(void *clientRef, const char *filename, uint64_t bytes, uint64_t packets)
{
    FileNotification_t *fn = ARKIME_TYPE_ALLOC0(FileNotification_t);
    fn->client = (CommandClient_t *)clientRef;
    fn->filename = g_strdup(filename);
    fn->bytes = bytes;
    fn->packets = packets;
    fn->isError = FALSE;
    arkime_command_client_incref(clientRef);
    g_idle_add(arkime_command_notify_idle_cb, fn);
}
/******************************************************************************/
void arkime_command_notify_file_error(void *clientRef, const char *filename)
{
    FileNotification_t *fn = ARKIME_TYPE_ALLOC0(FileNotification_t);
    fn->client = (CommandClient_t *)clientRef;
    fn->filename = g_strdup(filename);
    fn->isError = TRUE;
    arkime_command_client_incref(clientRef);
    g_idle_add(arkime_command_notify_idle_cb, fn);
}
/******************************************************************************/
LOCAL int arkime_command_cmp(const void *a, const void *b)
{
    return strcmp((*(Command_t **)a)->name, (*(Command_t **)b)->name);
}
/******************************************************************************/
LOCAL void arkime_command_single_help(BSB *bsb, const Command_t *cmd)
{
    static const char indent[] = "                                                             ";
    int len = maxCommandLen - MIN(MAX_INDENT, strlen(cmd->name));
    BSB_EXPORT_sprintf(*bsb, "%s %.*s - %s\n", cmd->name, len, indent, cmd->help);
    if (cmd->options) {
        for (guint o = 0; o < cmd->options->len; o += 2) {
            len = maxCommandLen - MIN(MAX_INDENT, strlen((char *)g_ptr_array_index(cmd->options, o)));
            BSB_EXPORT_sprintf(*bsb, "  %s %.*s   %s\n", (char *)g_ptr_array_index(cmd->options, o), len, indent, (char *)g_ptr_array_index(cmd->options, o + 1));
        }
    }
}
/******************************************************************************/
LOCAL void arkime_command_help(int argc, char **argv, gpointer cc)
{
    char help[20000];
    BSB bsb;
    BSB_INIT(bsb, help, sizeof(help));

    if (argc == 2) {
        const Command_t *cmd = g_hash_table_lookup(commandsHash, argv[1]);
        if (!cmd) {
            arkime_command_respond(cc, "Unknown command\n", -1);
            return;
        }
        arkime_command_single_help(&bsb, cmd);
        arkime_command_respond(cc, help, BSB_LENGTH(bsb));
        return;
    }

    if (!commandsArraySorted) {
        g_ptr_array_sort(commandsArray, arkime_command_cmp);
        commandsArraySorted = TRUE;
    }

    for (guint i = 0; i < commandsArray->len; i++) {
        const Command_t *cmd = g_ptr_array_index(commandsArray, i);
        arkime_command_single_help(&bsb, cmd);
    }

    arkime_command_respond(cc, help, BSB_LENGTH(bsb));
}
/******************************************************************************/
LOCAL void arkime_command_exit(int UNUSED(argc), char UNUSED(**argv), gpointer cc)
{
    // commandList runs commands with no client connection (cc == NULL); nothing to close
    if (cc)
        arkime_command_client_free(cc);
}
/******************************************************************************/
GSocketAddress *g_unix_socket_address_new(const gchar *path);
void arkime_command_init()
{
    arkime_command_register("help", arkime_command_help, "This help");
    arkime_command_register("exit", arkime_command_exit, "Close the connection, can also use Ctrl-D");

    if (!config.commandSocket) {
        return;
    }

    GError                   *error = NULL;
    GSocket                  *socket;
    GSocketAddress           *addr;

    socket = g_socket_new(G_SOCKET_FAMILY_UNIX, G_SOCKET_TYPE_STREAM, 0, &error);

    if (!socket || error) {
        CONFIGEXIT("Error creating command: %s", arkime_gerror_message(error));
    }

    unlink(config.commandSocket);
    addr = g_unix_socket_address_new(config.commandSocket);

    if (!g_socket_bind(socket, addr, TRUE, &error)) {
        CONFIGEXIT("Error binding command socket: %s", arkime_gerror_message(error));
    }
    g_object_unref(addr);

    chmod(config.commandSocket, S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);

    if (!g_socket_listen(socket, &error)) {
        CONFIGEXIT("Error listening command socket: %s", arkime_gerror_message(error));
    }

    int fd = g_socket_get_fd(socket);

    arkime_watch_fd(fd, ARKIME_GIO_READ_COND, arkime_command_server_read_cb, socket);
}
/******************************************************************************/
void arkime_command_start()
{
    // Run Commands
    for (int i = 0; config.commandList && config.commandList[i]; i++) {
        arkime_command_run(config.commandList[i], NULL);
    }
}
