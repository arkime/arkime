import arkime


# qurey is misspelled, capture should stop at start up instead of on the first dns query
@arkime.on("dns.query", qurey="example.com")
def query(session):
    pass
