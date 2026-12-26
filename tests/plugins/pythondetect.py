import arkime
import arkime_session

FIELD = arkime.field("test.pydetect", db="test.pydetect")
CERT = arkime.detection("test.py-cert", name="Python test certificate", severity="high", scope="session",
                        ruleset="test", cve=["CVE-2026-0001", "CVE-2026-0002"], mitre="T1001")
CLOSE = arkime.detection("test.py-close", name="Python test close", severity="low", scope="pair", suppress=60)
COUNTS = arkime.counter("test.py", 3600)


@arkime.on("dns.query")
def query(session, query_host, query_type, query_class, opcode):
    arkime_session.add_string(session, FIELD, "query %s %s %s" % (query_host, query_type, opcode))


@arkime.on("dns.answer")
def answer(session, answer_name, answer_type, value, answer_ttl):
    arkime_session.add_string(session, FIELD, "answer %s %s %s %d" % (answer_name, answer_type, value, answer_ttl))


@arkime.on("dns.response")
def response(session, query_host, query_type, status, answers):
    arkime_session.add_string(session, FIELD, "response %s %s %d" % (query_host, status, answers))


@arkime.on("tls.client_hello")
def client_hello(session, host_http, ja4):
    arkime_session.add_string(session, FIELD, "client_hello %s %s" % (host_http, ja4))


@arkime.on("tls.server_hello")
def server_hello(session, version, cipher):
    arkime_session.add_string(session, FIELD, "server_hello %s %s" % (version, cipher))


# Each certificate once by its subject, the counter has how many different subjects there were
@arkime.on("tls.certificate")
def certificate(session, subject_cn, issuer_cn, notbefore, notafter, self_signed, ca):
    n = arkime_session.count_unique(session, COUNTS, "subjects", subject_cn)
    arkime_session.add_string(session, FIELD, "certificate %s %s ca=%d subjects=%d" % (subject_cn, issuer_cn, ca, n))
    arkime_session.detect(session, CERT, "Certificate %s" % subject_cn, {"issuer": issuer_cn, "ca": bool(ca), "subjects": n}, subject_cn)


def made_late(func, *args):
    try:
        func(*args)
        return True
    except RuntimeError:
        return False


@arkime.on("session.close")
def close(session, state):
    n = arkime_session.count(session, COUNTS, "closes")
    # Counters and rules can only be made while the script loads
    late = made_late(arkime.counter, "test.py-late", 60) or made_late(arkime.detection_define, "test.py-late", "name:Late")
    arkime_session.add_string(session, FIELD, "close %s %d late=%s" % (state, n, "true" if late else "false"))
    arkime_session.detect(session, CLOSE, evidence={"closes": n})
