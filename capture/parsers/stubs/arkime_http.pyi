"""
Python Arkime Http Module

The Python Arkime Http module makes async HTTP requests, such as asking another service about a session.
The API is very unpythonic and treats the server as a opaque object that needs to be passed around.
Added in 7.0.
"""

from .types import ArkimeHttpServer, HttpResponseCb

# === Methods ===
def create_server(hostports: str, maxConnections: int, maxRequests: int) -> ArkimeHttpServer:
    """
    Create a server object for the urls requests will be sent to. It is assumed the same server
    will be contacted repeatedly, so create it once at startup and reuse it for every request.
    In the reader interpreters, which can't make requests, it returns 0.

    Args:
        hostports: Comma separated list of base urls (e.g., "http://localhost:8080").
        maxConnections: Maximum number of connections to the server.
        maxRequests: Maximum number of outstanding requests, more than this are dropped.

    Returns:
        ArkimeHttpServer: The server object for request() and free_server().
    """
    ...

def free_server(server: ArkimeHttpServer) -> None:
    """
    Free a server object that is no longer needed. Don't use it afterwards. Requests still waiting
    are finished first, and the server is freed on the main thread, which runs its requests.

    Args:
        server: The server object from create_server().
    """
    ...

def request(server: ArkimeHttpServer, method: str, path: str, data: str | bytes | None, responseCb: HttpResponseCb) -> bool:
    """
    Send a request to the server without waiting for the response. The responseCb is called later
    on the same packet thread. To use a session in the responseCb call arkime_session.incref()
    before the request and arkime_session.decref() in the responseCb.

    Args:
        server: The server object from create_server().
        method: The HTTP method (e.g., "GET", "POST").
        path: The full path and query string, already encoded.
        data: The request body, None or "" for no body.
        responseCb: The callback function with signature (code, data) -> None.

    Returns:
        bool: True if the request was queued. False if it was dropped and responseCb will never
        be called, which happens when the server has too many outstanding requests.
    """
    ...
