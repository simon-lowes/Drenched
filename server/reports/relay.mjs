// The report relay on its own: a small Node server for a VPS, doing what the Worker's
// /v1/report route does (src/reports.js). Settings come only from the environment:
//
//   REPORT_TO             where reports are emailed (required; never in the repo)
//   REPORT_FROM           the sender, on a domain verified in Resend, e.g. "Drenched reports <reports@example.com>"
//   RESEND_API_KEY        a Resend key with sending access
//   TRUSTED_PROXY_CIDRS   optional comma-separated CIDRs/IPs whose X-Forwarded-For header is trusted
//                         (defaults to loopback and private/Docker proxy ranges)
//   PORT                  default 8080
//
// It answers POST /v1/report and GET /health, and nothing else.

import { createServer } from 'node:http';
import { BlockList, isIPv4, isIPv6 } from 'node:net';

import { LIMITS, reportHandler, reportLimiter, resendReportMailer } from '../src/reports.js';

const env = process.env;
const configured = Boolean (env.REPORT_TO && env.REPORT_FROM && env.RESEND_API_KEY);
const log = (line) => console.log (`${new Date().toISOString()} ${line}`);

function handlerFromEnvironment ()
{
    return reportHandler ({
        send: configured ? resendReportMailer ({ apiKey: env.RESEND_API_KEY, from: env.REPORT_FROM, to: env.REPORT_TO }) : null,
        allow: reportLimiter(),
        log,
    });
}

// Cloudflare's addresses (https://www.cloudflare.com/ips-v4 and ips-v6, 2026-11-10). Only a
// request that reached us from one of these carries a cf-connecting-ip we can believe.
const cloudflare = new BlockList();

for (const range of ['173.245.48.0/20', '103.21.244.0/22', '103.22.200.0/22', '103.31.4.0/22', '141.101.64.0/18',
                     '108.162.192.0/18', '190.93.240.0/20', '188.114.96.0/20', '197.234.240.0/22', '198.41.128.0/17',
                     '162.158.0.0/15', '104.16.0.0/13', '104.24.0.0/14', '172.64.0.0/13', '131.0.72.0/22'])
    cloudflare.addSubnet (range.split ('/')[0], Number (range.split ('/')[1]), 'ipv4');

for (const range of ['2400:cb00::/32', '2606:4700::/32', '2803:f800::/32', '2405:b500::/32', '2405:8100::/32',
                     '2a06:98c0::/29', '2c0f:f248::/32'])
    cloudflare.addSubnet (range.split ('/')[0], Number (range.split ('/')[1]), 'ipv6');

const DEFAULT_TRUSTED_PROXIES = ['127.0.0.0/8', '10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16', '::1/128', 'fc00::/7'];

export function trustedProxyList (entries = DEFAULT_TRUSTED_PROXIES)
{
    const list = new BlockList();

    for (const raw of entries)
    {
        const entry = String (raw ?? '').trim();
        if (entry === '')
            continue;

        const parts = entry.split ('/');
        if (parts.length > 2)
            continue;

        const ip = parts[0].trim();
        const type = isIPv6 (ip) ? 'ipv6' : isIPv4 (ip) ? 'ipv4' : '';
        if (type === '')
            continue;

        if (parts.length === 1)
        {
            list.addAddress (ip, type);
        }
        else
        {
            const prefix = Number (parts[1].trim());
            const max = type === 'ipv6' ? 128 : 32;
            if (Number.isInteger (prefix) && prefix >= 0 && prefix <= max)
                list.addSubnet (ip, prefix, type);
        }
    }

    return list;
}

const trustedProxies = trustedProxyList (env.TRUSTED_PROXY_CIDRS !== undefined
    ? env.TRUSTED_PROXY_CIDRS.split (',')
    : DEFAULT_TRUSTED_PROXIES);

function plainAddress (text)
{
    const address = String (text ?? '').trim().replace (/^::ffff:(?=\d+\.)/i, '');
    return isIPv4 (address) || isIPv6 (address) ? address : '';
}

function isInBlockList (list, address)
{
    try
    {
        return address !== '' && list.check (address, isIPv6 (address) ? 'ipv6' : 'ipv4');
    }
    catch
    {
        return false;
    }
}

function isCloudflare (address)
{
    return isInBlockList (cloudflare, address);
}

// Expands compressed IPv6 (including :: and embedded IPv4 tails) to 8 full 16-bit groups
// before taking the /64 prefix so sibling addresses always land in the same bucket.
function ipv6Prefix64 (address)
{
    let text = address.toLowerCase();
    const lastColon = text.lastIndexOf (':');

    if (lastColon !== -1 && text.slice (lastColon + 1).includes ('.'))
    {
        const octets = text.slice (lastColon + 1).split ('.').map (Number);
        if (octets.length !== 4 || octets.some ((n) => ! Number.isInteger (n) || n < 0 || n > 255))
            return 'unknown';

        const hi = ((octets[0] << 8) | octets[1]).toString (16);
        const lo = ((octets[2] << 8) | octets[3]).toString (16);
        text = `${text.slice (0, lastColon + 1)}${hi}:${lo}`;
    }

    const halves = text.split ('::');
    if (halves.length > 2)
        return 'unknown';

    let groups;
    if (halves.length === 2)
    {
        const left = halves[0] === '' ? [] : halves[0].split (':');
        const right = halves[1] === '' ? [] : halves[1].split (':');
        const missing = 8 - left.length - right.length;
        if (missing < 0)
            return 'unknown';

        groups = [...left, ...Array (missing).fill ('0'), ...right];
    }
    else
    {
        groups = text.split (':');
    }

    if (groups.length !== 8 || groups.some ((g) => ! /^[0-9a-f]{1,4}$/.test (g)))
        return 'unknown';

    return groups.slice (0, 4).map ((g) => parseInt (g, 16).toString (16)).join (':') + '::/64';
}

// The address a report is counted against. The VPS's proxy (Traefik) adds the address it was
// reached from as the last X-Forwarded-For entry; X-Forwarded-For is only trusted when the
// TCP peer itself is a trusted proxy. Anything before that, and cf-connecting-ip, the sender
// can write, so cf-connecting-ip only counts when that peer hop is Cloudflare.
// IPv6 is counted per /64, the block one connection usually has.
export function addressOf (request, proxies = trustedProxies)
{
    const remote = plainAddress (request.socket?.remoteAddress);
    const fromTrustedProxy = isInBlockList (proxies, remote);
    const chain = fromTrustedProxy ? String (request.headers['x-forwarded-for'] ?? '').split (',') : [];
    const peer = (fromTrustedProxy ? plainAddress (chain.at (-1)) : '') || remote;
    const sender = isCloudflare (peer) ? plainAddress (request.headers['cf-connecting-ip']) || peer : peer;

    if (sender === '')
        return 'unknown';

    return isIPv6 (sender) ? ipv6Prefix64 (sender) : sender;
}

const answerWith = (response, status, body) =>
{
    if (! response.headersSent && ! response.destroyed)
    {
        response.writeHead (status, { 'content-type': 'application/json', 'cache-control': 'no-store' });
        response.end (body);
    }
};

export function relayServer (handle = handlerFromEnvironment())
{
    return createServer (async (request, response) =>
    {
        // A request that fails half way (the sender hangs up mid-upload, a method fetch's
        // Request won't take) gets an answer if it can; it must never end the relay.
        try
        {
            const path = (request.url ?? '/').split ('?')[0].replace (/\/+$/, '') || '/';

            if (path === '/health' && request.method === 'GET')
                return answerWith (response, 200, '{"ok":true}');

            if (path !== '/v1/report')
                return answerWith (response, 404, '{"error":"not-found"}');

            if (request.method !== 'POST')
                return answerWith (response, 405, '{"error":"method"}');

            // Stops reading at the limit: a huge upload is refused, not kept.
            const pieces = [];
            let size = 0;

            for await (const piece of request)
            {
                size += piece.length;

                if (size > LIMITS.body)
                {
                    response.setHeader ('connection', 'close');
                    answerWith (response, 413, '{"error":"too-large"}');
                    request.destroy();
                    return;
                }

                pieces.push (piece);
            }

            const answer = await handle (new Request ('http://relay' + path, {
                method: 'POST',
                headers: { 'content-length': String (size) },
                body: Buffer.concat (pieces),
            }), addressOf (request));

            const text = await answer.text();

            if (! response.headersSent && ! response.destroyed)
            {
                response.writeHead (answer.status, Object.fromEntries (answer.headers));
                response.end (text);
            }
        }
        catch (error)
        {
            log (`request failed: ${error?.code ?? error?.message ?? 'unknown'}`);
            answerWith (response, 400, '{"error":"bad-request"}');
        }
    });
}

if (import.meta.url === `file://${process.argv[1]}`)
{
    // A last guard: whatever goes wrong with one request, the relay keeps answering the rest.
    process.on ('unhandledRejection', (error) => log (`unhandled: ${error?.message ?? error}`));

    const port = Number (env.PORT ?? 8080);
    relayServer().listen (port, () => log (`report relay on port ${port}${configured ? '' : ' (not configured: reports answer 503)'}`));
}
