import os
import arkime_http

# Test plugin for tests/python.t
#
# A server freed right after a request, while the request is still waiting to be sent, used
# to be freed under it. Freeing it again used to free it twice. The answers are counted in the
# log, the request finishes before the server goes.

url = "http://127.0.0.1:" + os.environ.get("ARKIME_TEST_HTTP_PORT", "1")


def answered(code, data):
    print("pyhttpfree answered %d" % code, flush=True)


server = arkime_http.create_server(url, 1, 1)
arkime_http.request(server, "GET", "/free", None, answered)
arkime_http.free_server(server)
arkime_http.free_server(server)
