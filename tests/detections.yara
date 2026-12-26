rule YaraMeta: net pop3
{
    meta:
        description = "POP3 greeting; from the server"
        severity = "high"
        reference = "https://example.com/pop3"
        mitre = "T1071"
        sid = 9000001
        rev = 2
    strings:
        $ok = "+OK"
        $pop = "pop3" nocase
    condition:
        $ok at 0 and $pop
}

rule YaraScore
{
    meta:
        score = 65
    strings:
        $ok = "+OK"
    condition:
        $ok at 0
}

private rule YaraPrivate
{
    strings:
        $ok = "+OK"
    condition:
        $ok
}

rule YaraUsesPrivate
{
    condition:
        YaraPrivate
}

rule YaraCritical
{
    meta:
        severity = "Critical"
    strings:
        $ok = "+OK"
    condition:
        $ok at 0
}

rule YaraNumberSeverity
{
    meta:
        severity = 85
    strings:
        $ok = "+OK"
    condition:
        $ok at 0
}
