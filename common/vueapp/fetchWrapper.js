/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/
import setReqHeaders from './setReqHeaders';
import { startQuery, finishQuery } from './queryTimes';

export class ArkimeError extends Error {
  /**
   * @param {string} message - the error text
   * @param {object} [data] - the error body ({ text, i18n, i18nParams })
   * (status, the HTTP status code, is set when the response had one)
   */
  constructor (message, data) {
    super(message);
    this.text = message;
    if (data) { this.data = data; }
    if (data?.i18n) { this.i18n = data.i18n; }
    if (data?.i18nParams) { this.i18nParams = data.i18nParams; }
  }
}

/**
 * A wrapper function for making HTTP requests using the Fetch API.
 *
 * @param {Object} options - The options for the fetch request.
 * @param {string} options.url - REQUIRED The URL to which the request is sent.
 * @param {Object} [options.headers] - The headers to include with the request. Always uses 'Content-Type: application/json'.
 * @param {string} [options.method='GET'] - The HTTP method to use for the request. Defaults to 'GET'.
 * @param {Object} [options.params] - The URL parameters to include with the request.
 * @param {Object} [options.data] - The JSON data to include in the body of the request (will be stringified).
 * @param {AbortSignal} [options.signal] - An AbortSignal to cancel the request.
 * @param {boolean} [options.background] - A poll or typeahead request, left out of the footer's query times.
 * @param {string} [options.queryLabel] - The name the footer's query times show instead of the URL.
 * @param {string} [options.queryOwner] - The dashboard widget the request is for.
 * @param {function} [options.onResponse] - Called with the fetch Response before it is read (eg for its headers).
 * @param {boolean} [options.asText] - Read the body as text whatever Content-Type the server gives it.
 * @returns {Promise<Object>} The response data parsed as JSON.
 * @throws {Error} If the URL is missing, the response status is not in the range 200-299, or if there is a bsq error (bsq = build session query).
 */
export async function fetchWrapper (options) {
  // url is required for every request
  if (!options.url) { throw new Error('missing url'); }

  // but it shouldn't be part of the options
  let url = options.url;
  delete options.url;

  // set the request headers (including cookies)
  options.headers = setReqHeaders({ ...options.headers });

  if (!options.headers['Content-Type']) { // default content type is json
    options.headers['Content-Type'] = 'application/json';
  }

  if (!options.method) { // default method is GET
    options.method = 'GET';
  }

  if (options.params) { // add any params to the url
    for (const key in options.params) {
      // if it's an object, stringify it
      if (options.params[key] && typeof options.params[key] === 'object') {
        options.params[key] = JSON.stringify(options.params[key]);
      }
      if (options.params[key] === undefined) {
        delete options.params[key];
      }
    }
    const params = new URLSearchParams(options.params);
    if (params.toString()) {
      url += `?${params}`;
    }
    delete options.params;
  }

  // json data needs to be stringified in the body
  if (options.data && typeof options.data === 'object') {
    options.body = JSON.stringify(options.data);
    delete options.data;
  }

  const { background, queryLabel, queryOwner, onResponse, asText } = options;
  delete options.background;
  delete options.queryLabel;
  delete options.queryOwner;
  delete options.onResponse;
  delete options.asText;
  const query = background ? undefined : startQuery({ url, method: options.method, label: queryLabel, owner: queryOwner });

  let response;
  try {
    response = await fetch(url, options); // fetch the data!
    onResponse?.(response);
    const data = await checkResponse(response, options, asText);
    finishQuery(query, { serverMs: response.headers.get('x-arkime-response-time') });
    return data; // done!
  } catch (err) {
    finishQuery(query, { serverMs: response?.headers.get('x-arkime-response-time'), error: err });
    throw err;
  }
}

/**
 * Parses a response and throws on a bad status or an error in its body.
 * @param {Response} response - The fetch response
 * @param {Object} options - The fetch options (for the requested Content-Type)
 * @param {boolean} [asText] - Read the body as text whatever its Content-Type
 * @returns {Promise<Object>} The response data
 */
async function checkResponse (response, options, asText) {
  let data; // parse the response based on the content type
  const contentType = response.headers.get('Content-Type');
  if (asText) {
    data = await response.text();
  } else if (contentType?.includes('application/json') || (options.headers['Content-Type'] === 'application/json' && !contentType)) {
    // parse as JSON if response is JSON, or if we requested JSON and server didn't specify content type
    data = await response.json();
  } else if (
    options.headers['Content-Type'] === 'text/plain' || options.headers['Content-Type'] === 'text/html' ||
    contentType?.includes('text/plain') || contentType?.includes('text/html')
  ) {
    data = await response.text();
  }

  // catch bad status codes and throw an error
  if (response.status < 200 || response.status >= 300) {
    // Error bodies aren't always JSON-typed (e.g. text/plain or
    // application/x-ndjson), so a { success, text } body can arrive as a
    // string. Parse it so the specific message survives instead of falling
    // back to a bare "Internal Server Error".
    let errData = data;
    if (typeof errData === 'string' && /^\s*[[{]/.test(errData)) {
      try { errData = JSON.parse(errData); } catch (e) { /* not JSON, keep the text */ }
    }
    const errText = (errData && typeof errData === 'object' ? errData.text : errData) ||
      response.statusText || 'bad response status';
    const error = new ArkimeError(errText, (errData && typeof errData === 'object') ? errData : undefined);
    error.status = response.status;
    throw error;
  }

  if (data?.data?.bsqErr) { // check for a bsq error
    // bsq = build session query, a bad search expression has its key in i18n
    throw new ArkimeError(data.data.bsqErr, data.data.i18n ? data.data : undefined);
  }

  if (data?.error) { // check for a general error
    if (typeof data.error === 'object') {
      throw new ArkimeError(data.error.text || 'error', data.error);
    }
    // a bad search expression has its key beside the English
    if (data.errorI18n) {
      throw new ArkimeError(data.error, { text: data.error, i18n: data.errorI18n, i18nParams: data.errorI18nParams });
    }
    throw new Error(data.error);
  }

  return data;
}

/**
 * A wrapper function for making HTTP requests using the Fetch API with the ability to cancel the request.
 *
 * @param {Object} options - The options for the fetch request.
 * @param {string} options.url - REQUIRED The URL to which the request is sent.
 * @param {Object} [options.headers] - The headers to include with the request. Always uses 'Content-Type: application/json'.
 * @param {string} [options.method='GET'] - The HTTP method to use for the request. Defaults to 'GET'.
 * @param {Object} [options.params] - The URL parameters to include with the request.
 * @param {Object} [options.data] - The JSON data to include in the body of the request (will be stringified).
 * @param {AbortSignal} [options.signal] - An AbortSignal to cancel the request.
 * @returns {AbortController} The AbortController used to cancel the request.
 * @returns {Promise<Object>} The response data parsed as JSON.
 * @throws {Error} If the URL is missing, the response status is not in the range 200-299, or if there is a bsq error (bsq = build session query).
 */
export function cancelFetchWrapper (options) {
  const controller = new AbortController();
  options.signal = controller.signal;
  return { controller, fetcher: fetchWrapper(options) };
}
