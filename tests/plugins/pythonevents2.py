import functools
import arkime
import arkime_session

# Same function name as pythonevents.py, each script has its own globals
PREFIX = "second"


@arkime.on("http.request")
def request(session, method, target):
    arkime_session.add_string(session, "test.pyevent", "%s %s" % (PREFIX, target))


# A bound method gets the same arguments as a function, self isn't counted as one
class Handlers:
    def on_request(self, session, method):
        arkime_session.add_string(session, "test.pyevent", "bound %s" % method)


arkime.on("http.request")(Handlers().on_request)


# A handler without __code__ gets every argument
def tagged(tag, session, *args):
    arkime_session.add_string(session, "test.pyevent", "%s %d" % (tag, len(args)))


arkime.on("http.request")(functools.partial(tagged, "partial"))
