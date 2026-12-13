import arkime
import arkime_session

# Same function name as pythonevents.py, each script has its own globals
PREFIX = "second"


@arkime.on("http.request")
def request(session, method, target):
    arkime_session.add_string(session, "test.pyevent", "%s %s" % (PREFIX, target))
