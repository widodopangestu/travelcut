import { vi } from 'vitest';

export interface Call {
  method: string;
  path: string;
  query: URLSearchParams;
  body: unknown;
}

export type Answer = string | number | boolean | null | object | ((call: Call) => unknown);

export interface Reply {
  status: number;
  body: unknown;
}

export const reply = (status: number, body: unknown): Reply => ({ status, body });

// A plain-text answer (e.g. a prompt package), not JSON.
export const text = (body: string) => ({ plainText: body });
const isText = (x: unknown): x is { plainText: string } =>
  typeof x === 'object' && x !== null && 'plainText' in x && Object.keys(x).length === 1;

const isReply = (x: unknown): x is Reply =>
  typeof x === 'object' && x !== null && 'status' in x && 'body' in x && Object.keys(x).length === 2;

// A fake travelcut-server: "GET /api/projects" -> JSON (or a function of the call, or reply()).
export function fakeServer(routes: Record<string, Answer>) {
  const calls: Call[] = [];
  const fetchMock = vi.fn(async (input: RequestInfo | URL, init?: RequestInit) => {
    // Relative paths (fetchRaw) are resolved like the browser does.
    // jsdom File/Blob bodies (uploads) cannot go into a Node Request: send their text instead.
    const blob = init?.body as { text?: () => Promise<string> } | null | undefined;
    if (init && typeof blob?.text === 'function') {
      init = { ...init, body: await blob.text() };
    }
    const request = input instanceof Request ? input : new Request(new URL(String(input), 'http://localhost'), init);
    const url = new URL(request.url, 'http://localhost');
    let body: unknown = undefined;
    const text = await request.clone().text();
    if (text) {
      try {
        body = JSON.parse(text);
      } catch {
        body = text;
      }
    }
    const call: Call = { method: request.method, path: url.pathname, query: url.searchParams, body };
    calls.push(call);
    const key = `${request.method} ${url.pathname}`;
    let answer: unknown = routes[key];
    if (answer === undefined) {
      return new Response(JSON.stringify({ error: { code: 'not_found', message: `Alamat API ${url.pathname} tidak ada.` } }), {
        status: 404,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    if (typeof answer === 'function') {
      answer = (answer as (c: Call) => unknown)(call);
    }
    if (isText(answer)) {
      return new Response(answer.plainText, { status: 200, headers: { 'Content-Type': 'text/markdown; charset=utf-8' } });
    }
    const { status, body: out } = isReply(answer) ? answer : { status: 200, body: answer };
    return new Response(JSON.stringify(out), { status, headers: { 'Content-Type': 'application/json' } });
  });
  vi.stubGlobal('fetch', fetchMock);
  return { calls, fetchMock, find: (method: string, path: string) => calls.filter((c) => c.method === method && c.path === path) };
}

// WebSocket stand-in driven by the test.
export class FakeSocket {
  static instances: FakeSocket[] = [];
  onopen: (() => void) | null = null;
  onmessage: ((e: MessageEvent<string>) => void) | null = null;
  onclose: (() => void) | null = null;
  onerror: (() => void) | null = null;
  closed = false;
  constructor(readonly url: string) {
    FakeSocket.instances.push(this);
  }
  open() {
    this.onopen?.();
  }
  send(data: unknown) {
    this.onmessage?.({ data: JSON.stringify(data) } as MessageEvent<string>);
  }
  close() {
    if (!this.closed) {
      this.closed = true;
      this.onclose?.();
    }
  }
  static latest() {
    return FakeSocket.instances[FakeSocket.instances.length - 1];
  }
  static reset() {
    FakeSocket.instances = [];
  }
}

export const socketFactory = (url: string) => new FakeSocket(url) as unknown as WebSocket;
