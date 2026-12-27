import assert from "node:assert/strict";
import { EventEmitter } from "node:events";
import * as net from "node:net";
import { describe, it } from "node:test";

import { Client } from "../src/client.js";
import { SharedLink } from "../src/link.js";

const fake = (): Client => Object.assign(new EventEmitter(), { close() {} }) as unknown as Client;

describe("shared link", () => {
  it("opens one connection for overlapping callers and a new one after it drops", async () => {
    let opened = 0;
    const clients: Client[] = [];
    const link = new SharedLink(async () => {
      opened++;
      const c = fake();
      clients.push(c);
      return c;
    });
    const [a, b] = await Promise.all([link.get(), link.get()]);
    assert.equal(a, b);
    assert.equal(opened, 1);
    clients[0].emit("close", new Error("gone"));
    assert.notEqual(await link.get(), a);
    assert.equal(opened, 2);
  });

  it("runs work one piece at a time and survives a failed connect", async () => {
    let fail = true;
    const link = new SharedLink(async () => {
      if (fail) {
        fail = false;
        throw new Error("down");
      }
      return fake();
    });
    await assert.rejects(link.use(async () => 1), /down/);
    const order: number[] = [];
    await Promise.all([
      link.use(async () => { await new Promise((r) => setTimeout(r, 30)); order.push(1); }),
      link.use(async () => { order.push(2); }),
    ]);
    assert.deepEqual(order, [1, 2]);
  });
});

describe("login queue", () => {
  it("never has two unauthenticated connections to one target", async () => {
    let waiting = 0;
    let most = 0;
    const server = net.createServer((socket) => {
      waiting++;
      most = Math.max(most, waiting);
      socket.on("data", (d) => {
        if (d.toString().startsWith("hello")) {
          setTimeout(() => {
            waiting--;
            socket.write("ok\n");
          }, 40);
        }
      });
      socket.on("error", () => {});
    });
    await new Promise<void>((r) => server.listen(0, "127.0.0.1", r));
    const port = (server.address() as net.AddressInfo).port;
    const clients = await Promise.all([1, 2, 3].map(() => Client.connect("127.0.0.1", port, undefined, { pingMs: 0 })));
    clients.forEach((c) => c.close());
    server.close();
    assert.equal(most, 1);
  });
});
