import arkime
import arkime_session

FIELD = arkime.field("test.pysurrogate", db="test.pysurrogate")
RULE = arkime.detection("test.py-surrogate", name="Python test surrogate", severity="low", scope="session")
COUNTS = arkime.counter("test.surrogate", 3600)

# What an event gives a script for the bytes caf\xe9, which aren't utf-8
VALUE = b"caf\xe9".decode("utf-8", "surrogateescape")


def raises(func, *args):
    try:
        func(*args)
        return "none"
    except (TypeError, ValueError) as e:
        return type(e).__name__


@arkime.on("session.close")
def close(session, state):
    # The str and the bytes are the same key and value
    n = [arkime_session.count(session, COUNTS, VALUE),
         arkime_session.count(session, COUNTS, b"caf\xe9"),
         arkime_session.count_unique(session, COUNTS, "unique", VALUE),
         arkime_session.count_unique(session, COUNTS, "unique", b"caf\xe9")]
    arkime_session.add_string(session, FIELD, "counts %d %d %d %d" % tuple(n))
    arkime_session.add_string(session, FIELD, "bad %s %s %s" % (
        raises(arkime_session.count, session, COUNTS, 5),
        raises(arkime_session.count_unique, session, COUNTS, "unique", None),
        raises(arkime_session.count, 0, COUNTS, VALUE)))
    arkime_session.detect(session, RULE, "Message " + VALUE, {"value": VALUE, "list": [VALUE, "ok"], "k" + VALUE: 1}, VALUE)
