import arkime
import arkime_session

# Test plugin for tests/python.t
#
# The 33rd http callback of a kind is refused. Each interpreter has to refuse it, so the
# script stops at the same place in all of them. When only the first did, the others went
# on to register the classifier below, which the first didn't, and a packet thread other
# than the first called a NULL callback.


def nothing(session, data):
    pass


def classify(session, data, length, which):
    arkime_session.add_tag(session, "pyhttpmax")


for i in range(33):
    arkime.register_http_cb(arkime.HTTP_URL, nothing)

arkime.register_tcp_classifier("pyhttpmax", 0, b"GET ", classify)
