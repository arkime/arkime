import arkime
import arkime_session

PYEVENT = arkime.field("test.pyevent", db="test.pyevent")
NETS = arkime.nets("10.0.0.0/8;$internal")
INTERNAL = arkime.nets("$internal")


# A handler gets the session handle and the event arguments in the event's order, as many as it takes
@arkime.on("http.request")
def request(session, method, target, uri_path, host_http, version, num):
    arkime_session.add_string(session, PYEVENT, "request %d %s %s %s %s" % (num, method, uri_path, host_http, version))


@arkime.on("http.response")
def response(session, statuscode, version, num, statusmsg):
    arkime_session.add_string(session, PYEVENT, "response %d %d %s" % (num, statuscode, statusmsg))


# The filter is checked before python is called, so this only runs for the one header
@arkime.on("http.response.header", name="Location")
def header(session, name, value):
    arkime_session.set_attr(session, "headers", (arkime_session.get_attr(session, "headers") or 0) + 1)
    arkime_session.add_string(session, PYEVENT, "header %s %s" % (name, value))


@arkime.on("http.response.done")
def done(session, statuscode, bodylen_dst, num):
    arkime_session.add_string(session, PYEVENT, "done %d %d headers=%d internal=%s,%s" % (
        num, statuscode, arkime_session.get_attr(session, "headers") or 0,
        arkime_session.in_nets(session, INTERNAL, 0), arkime_session.in_nets(session, NETS, 0)))


# options is bytes, the raw TCP options
@arkime.on("tcp.syn")
def syn(session, synack, window, options):
    arkime_session.add_string(session, PYEVENT, "syn %d %d %s %d %d" % (synack, window, type(options).__name__, len(options), options[0]))


# Without the decorator every argument is passed
def everything(session, statuscode, version, num, statusmsg):
    arkime_session.add_string(session, PYEVENT, "everything %d %s %s %d" % (statuscode, statusmsg, version, num))


arkime.event_subscribe("http.response", everything)
