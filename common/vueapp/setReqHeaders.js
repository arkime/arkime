/**
 * Copyright Yahoo Inc.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Gets a cookie given its name and returns undefined if it can't be found
 * @param {String} cookieName - The name of the cookie to retrieve
 * @returns {String} cookie - The value of the cookie or undefined if it can't be found
 */
function getCookie (cookieName) {
  return document.cookie.match('(^|;)\\s*' + cookieName + '\\s*=\\s*([^;]+)')?.pop() || undefined;
}

/**
 * Sets the xsrf headers for arkime, cont3xt, parliament and wise fetch requests
 * If supplied existing headers, combines those with the new cookie headers
 * as well as an 'X-Requested-With': 'XMLHttpRequest' header
 * @param {Object} headers - The existing headers to combine with the new xsrf headers
 * @returns {object} headers - The http headers object including the supplied
 *                             headers, 'X-Requested-With', and the cookies
 */
export default function setReqHeaders (headers) {
  const combinedHeaders = {
    ...headers,
    'X-Requested-With': 'XMLHttpRequest'
  };

  const arkimeCookie = getCookie('ARKIME-COOKIE');
  const cont3xtCookie = getCookie('CONT3XT-COOKIE');
  const parliamentCookie = getCookie('PARLIAMENT-COOKIE');
  const wiseCookie = getCookie('WISE-COOKIE');

  if (cont3xtCookie) {
    combinedHeaders['x-cont3xt-cookie'] = decodeURIComponent(cont3xtCookie);
  }

  if (arkimeCookie) {
    combinedHeaders['x-arkime-cookie'] = decodeURIComponent(arkimeCookie);
  }

  if (parliamentCookie) {
    combinedHeaders['x-parliament-cookie'] = decodeURIComponent(parliamentCookie);
  }

  if (wiseCookie) {
    combinedHeaders['x-wise-cookie'] = decodeURIComponent(wiseCookie);
  }

  return combinedHeaders;
}
