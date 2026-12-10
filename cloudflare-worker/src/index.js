export class PresenceRoom {
  constructor(state, env) {
    this.state = state;
    this.env = env;
  }

  async fetch(request) {
    const url = new URL(request.url);
    if (request.method === "POST" && url.pathname === "/presence") {
      const body = await request.json();
      if (!body || typeof body.id !== "number" || typeof body.name !== "string")
        return Response.json({ error: "invalid presence" }, { status: 400 });

      const now = Date.now();
      await this.state.storage.put(String(body.id), {
        id: body.id,
        name: body.name.slice(0, 64),
        seen: now,
      });
      return Response.json({ ok: true });
    }

    if (request.method === "GET" && url.pathname === "/presence") {
      const entries = await this.state.storage.list();
      const now = Date.now();
      const users = [];
      for (const [key, value] of entries) {
        if (now - value.seen > 15000) {
          await this.state.storage.delete(key);
          continue;
        }
        users.push(value);
      }
      return Response.json({ users });
    }

    return new Response("Not found", { status: 404 });
  }
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (request.headers.get("Authorization") !== `Bearer ${env.PRESENCE_TOKEN}`)
      return new Response("Unauthorized", { status: 401 });

    if (url.pathname !== "/presence")
      return new Response("Not found", { status: 404 });

    const id = env.PRESENCE_ROOM.idFromName("banana-shooter");
    return env.PRESENCE_ROOM.get(id).fetch(request);
  },
};
