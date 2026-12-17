-- qurey is misspelled, capture should stop at start up instead of on the first dns query
Arkime.on("dns.query", {qurey = "example.com"}, function(session) end)
