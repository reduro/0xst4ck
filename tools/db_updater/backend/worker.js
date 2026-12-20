// clemtout-db Cloudflare Worker
// Public hostname: https://clemtoutlauncher-db.clemtoutlauncher.workers.dev
// Proxies to the Oracle VPS through sslip.io (CF blocks subrequests to bare IPs).
// A SHARED_SECRET header makes direct VPS access impossible — only this
// Worker can reach /clemtout-db/* on the origin.

const ORIGIN = "http://140-238-217-74.sslip.io";
const PATH_PREFIX = "/clemtout-db";
const MAX_BODY = 1_500_000;

const ROUTES = new Set([
  "POST /contribute",
  "GET /stats",
  "GET /depot_key.json.gz",
  "GET /",
]);

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    const route = `${request.method} ${url.pathname}`;

    if (!ROUTES.has(route)) {
      return json({ error: "not found" }, 404);
    }

    if (route === "POST /contribute") {
      const ct = request.headers.get("content-type") || "";
      if (!ct.includes("application/json")) {
        return json({ error: "content-type must be application/json" }, 400);
      }
      const len = parseInt(request.headers.get("content-length") || "0", 10);
      if (len > MAX_BODY) {
        return json({ error: "payload too large" }, 413);
      }
    }

    if (!env.SHARED_SECRET) {
      return json({ error: "worker misconfigured" }, 500);
    }

    const upstream = ORIGIN + PATH_PREFIX + url.pathname + url.search;
    const headers = new Headers();
    headers.set("X-Clemtout-Token", env.SHARED_SECRET);
    headers.set("X-Real-IP", request.headers.get("CF-Connecting-IP") || "");
    const ua = request.headers.get("user-agent");
    if (ua) headers.set("User-Agent", ua);
    const incomingCt = request.headers.get("content-type");
    if (incomingCt) headers.set("Content-Type", incomingCt);

    const init = { method: request.method, headers };
    if (["POST", "PUT", "PATCH"].includes(request.method)) {
      init.body = await request.arrayBuffer();
    }

    let resp;
    try {
      resp = await fetch(upstream, init);
    } catch (e) {
      return json({ error: "upstream unreachable" }, 502);
    }

    const outHeaders = new Headers();
    const passthrough = ["content-type", "content-disposition", "x-row-count", "cache-control"];
    for (const h of passthrough) {
      const v = resp.headers.get(h);
      if (v) outHeaders.set(h, v);
    }
    return new Response(resp.body, { status: resp.status, headers: outHeaders });
  },
};

function json(obj, status = 200) {
  return new Response(JSON.stringify(obj), {
    status,
    headers: { "content-type": "application/json" },
  });
}
