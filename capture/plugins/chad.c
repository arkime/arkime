/******************************************************************************/
/* chad.c  -- CHAD implementation as plugin
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL char     CHAD_ORDER_ARR[] =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890=";


LOCAL char     CHAD_HTTP_CONFIG[] = "host;accept;accept-encoding;accept-language;accept-charset;te;connection;referer;user-agent;cookie;content-encoding;keep-alive;ua-cpu;pragma;content-type;content-length;if-modified-since;trailer;transfer-encoding;via;x-forwarded-for;proxy-connection;userip;upgrade;authorization;expect;if-match;if-none-match;if-range;if-unmodified-since;max-forwards;proxy-authorization;range;server;warning;cache-control";

LOCAL char     CHAD_HTTP_IGNORE[] = "X-IPINTELL;rpauserdata;rspauth;x-novinet;x-is-aol;x-lb-client-ip;x-lb-client-ssl;x-ssl-offload;dnt;X-CHAD;X-QS-CHAD;X-POST-CHAD;X-OREO-CHAD";


LOCAL char     CHAD_SMTP_CONFIG[] = "received;message-id;reply-to;from;to;subject;date;mime-version;content-transfer-encoding;x-priority;x-msmail-priority;x-mailer;x-mimeole;content-type;content-disposition;user-agent;dkim-signature;domainkey-signature;cc;sender;delivered-to;errors-to;precedence;importance;X-Virus-Scanned";

LOCAL char     CHAD_SMTP_IGNORE[] = "x-freebsd-cvs-branch;x-beenthere;x-mailman-version;list-unsubscribe;list-subscribe;list-id;list-archive;list-post;list-help;x-return-path-hint;x-roving-id;x-lumos-senderid;x-roving-campaignid;x-roving-streamid;x-server-id;x-antiabuse;x-aol-ip;x-originalarrivaltime";

LOCAL int chad_plugin_num;
LOCAL int chad_http_num;
LOCAL int chad_email_num;

/******************************************************************************/
typedef struct chad_token {
    struct chad_token    *c_next, *c_prev;
    char                 *str;
    uint32_t              c_hash;
    char                  letter;
    short                 c_bucket;
    int                   c_count;
} ChadToken_t;


HASH_VAR(c_, chadTokens, ChadToken_t, 151);
HASH_VAR(c_, chadSMTPTokens, ChadToken_t, 151);


/******************************************************************************/
LOCAL ChadToken_t *chad_token_add(char *item, char letter, gboolean http)
{
    ChadToken_t *token = ARKIME_TYPE_ALLOC(ChadToken_t);

    while (isspace(*item))
        item++;
    g_strchomp(item);

    token->str = g_ascii_strdown(item, -1);
    token->letter = letter;
    if (http)
        HASH_ADD(c_, chadTokens, token->str, token);
    else
        HASH_ADD(c_, chadSMTPTokens, token->str, token);
    return token;
}

/******************************************************************************/
LOCAL void chad_on_header_field(ArkimeSession_t *session, http_parser *UNUSED(hp), const char *field, size_t UNUSED(field_len))
{
    ChadToken_t *token;
    char letter;

    HASH_FIND(c_, chadTokens, field, token);
    if (token) {
        letter = token->letter;
    } else {
        letter = '_';
    }

    if (letter == 0)
        return;

    if (!session->pluginData[chad_plugin_num]) {
        session->pluginData[chad_plugin_num] = g_string_new_len(&letter, 1);
    } else {
        g_string_append_len(session->pluginData[chad_plugin_num], &letter, 1);
    }

}

/******************************************************************************/
LOCAL void chad_on_header_complete(ArkimeSession_t *session, http_parser *hp)
{
    if (session->pluginData[chad_plugin_num]) {
        if (hp->status_code == 0) {
            arkime_field_string_add(chad_http_num, session, ((GString *)session->pluginData[chad_plugin_num])->str, ((GString *)session->pluginData[chad_plugin_num])->len, TRUE);
        }
        g_string_truncate(session->pluginData[chad_plugin_num], 0);
    }
}
/******************************************************************************/
LOCAL void chad_smtp_on_header(ArkimeSession_t *session, const char *field, size_t UNUSED(field_len), const char *UNUSED(value), size_t UNUSED(value_len))
{
    ChadToken_t *token;
    char letter;

    HASH_FIND(c_, chadSMTPTokens, field, token);
    if (token) {
        letter = token->letter;
    } else {
        letter = '_';
    }

    if (letter == 0)
        return;

    if (!session->pluginData[chad_plugin_num]) {
        session->pluginData[chad_plugin_num] = g_string_new_len(&letter, 1);
    } else {
        g_string_append_len(session->pluginData[chad_plugin_num], &letter, 1);
    }

}
/******************************************************************************/
LOCAL void chad_smtp_on_header_complete(ArkimeSession_t *session)
{
    if (session->pluginData[chad_plugin_num]) {
        arkime_field_string_add(chad_email_num, session, ((GString *)session->pluginData[chad_plugin_num])->str, ((GString *)session->pluginData[chad_plugin_num])->len, TRUE);
        g_string_truncate(session->pluginData[chad_plugin_num], 0);
    }
}

/******************************************************************************/
LOCAL void chad_plugin_save(ArkimeSession_t *session, int UNUSED(final))
{
    if (session->pluginData[chad_plugin_num]) {
        g_string_free(session->pluginData[chad_plugin_num], TRUE);
        session->pluginData[chad_plugin_num] = 0;
    }
}
/******************************************************************************/
LOCAL void chad_plugin_init(char **chads, char **ignores, gboolean http)
{
    int i;
    int p;

    for (i = 0, p = 0; chads[i] && p < ARRAY_LEN(CHAD_ORDER_ARR) - 1; i++) {
        ChadToken_t *token;
        if (http)
            HASH_FIND(c_, chadTokens, chads[i], token);
        else
            HASH_FIND(c_, chadSMTPTokens, chads[i], token);
        if (token)
            continue;
        chad_token_add(chads[i], CHAD_ORDER_ARR[p], http);
        p++;
    }

    g_strfreev(chads);

    for (i = 0, p = 0; ignores[i] && p < 64; i++) {
        ChadToken_t *token;
        if (http)
            HASH_FIND(c_, chadTokens, ignores[i], token);
        else
            HASH_FIND(c_, chadSMTPTokens, ignores[i], token);
        if (token)
            continue;
        chad_token_add(ignores[i], 0, http);
        p++;
    }

    g_strfreev(ignores);
}
/******************************************************************************/
void arkime_plugin_init()
{
    chad_plugin_num = arkime_plugins_register("chad", TRUE);

    // An existing [headers-http-request] or [headers-email] chad entry is reused
    chad_http_num = arkime_field_define("http", "termfield",
                                        "http.request.chad", "http.request.chad", "http.request-chad",
                                        "Request header chad",
                                        ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                        "aliases", "[\"http.chad\"]",
                                        (char *)NULL);

    chad_email_num = arkime_field_define("email", "termfield",
                                         "email.chad", "email.chad", "email.header-chad",
                                         "Email header chad",
                                         ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    LOG("chad plugin num = %d", chad_plugin_num);

    HASH_INIT(c_, chadTokens, arkime_string_hash, arkime_string_cmp);
    chad_plugin_init(arkime_config_str_list(NULL, "chadHTTPItems", CHAD_HTTP_CONFIG),
                     arkime_config_str_list(NULL, "chadHTTPIgnores", CHAD_HTTP_IGNORE),
                     1);


    HASH_INIT(c_, chadSMTPTokens, arkime_string_hash, arkime_string_cmp);
    chad_plugin_init(arkime_config_str_list(NULL, "chadSMTPItems", CHAD_SMTP_CONFIG),
                     arkime_config_str_list(NULL, "chadSMTPIgnores", CHAD_SMTP_IGNORE),
                     0);

    arkime_plugins_set_cb("chad",
                          NULL,
                          NULL,
                          NULL,
                          NULL,
                          chad_plugin_save,
                          NULL,
                          NULL,
                          NULL
                         );

    arkime_plugins_set_http_cb("chad",
                               NULL,
                               NULL,
                               chad_on_header_field,
                               NULL,
                               chad_on_header_complete,
                               NULL,
                               NULL
                              );

    arkime_plugins_set_smtp_cb("chad",
                               chad_smtp_on_header,
                               chad_smtp_on_header_complete
                              );
}
