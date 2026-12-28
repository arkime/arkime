# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Loaded by the viewer tests with the test pcaps, fires when a server picks an old TLS version
import arkime
import arkime_session

OLD = arkime.detection("test.py-old-tls", name="Old TLS version", severity="medium", ruleset="test",
                       category="policy-violation", scope="dst", mitre="T1573")


@arkime.on("tls.server_hello")
def server_hello(session, version, cipher):
    if version in ("SSLv3", "TLSv1", "TLSv1.1"):
        arkime_session.detect(session, OLD, "The server picked %s" % version, {"cipher": cipher}, version)
