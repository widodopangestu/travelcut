import { describe, expect, it } from 'vitest';
import { api, ApiError, call, fetchRaw, mediaUrl, toApiError } from './client';
import { fakeServer, reply } from '../test/fakeServer';

describe('API client', () => {
  it('keeps the server message and detail', () => {
    const e = toApiError(422, { error: { code: 'validation', message: 'Rencana tidak valid.', detail: 'x' } });
    expect(e).toBeInstanceOf(ApiError);
    expect(e.message).toBe('Rencana tidak valid.');
    expect(e.code).toBe('validation');
    expect(e.detail).toBe('x');
  });

  it('explains common statuses without a body', () => {
    expect(toApiError(401, undefined).message).toMatch(/token/);
    expect(toApiError(403, 'x').message).toMatch(/ditolak/);
    expect(toApiError(502, undefined).message).toMatch(/Cek sistem/);
    expect(toApiError(500, undefined).message).toMatch(/kode 500/);
  });

  it('unwraps data and throws ApiError', async () => {
    fakeServer({
      'GET /api/health': { status: 'ok', version: '0.1.0' },
      'GET /api/projects': reply(409, { error: { code: 'conflict', message: 'Sedang diproses.' } }),
    });
    await expect(call(api.GET('/api/health'))).resolves.toEqual({ status: 'ok', version: '0.1.0' });
    await expect(call(api.GET('/api/projects'))).rejects.toMatchObject({ status: 409, message: 'Sedang diproses.' });
  });

  it('reports a server that cannot be reached', async () => {
    const offline = () => Promise.reject(new TypeError('Failed to fetch'));
    globalThis.fetch = offline as typeof fetch;
    await expect(call(api.GET('/api/health'))).rejects.toMatchObject({ code: 'network' });
    await expect(fetchRaw('/api/x')).rejects.toMatchObject({ code: 'network' });
  });

  it('fetchRaw keeps error bodies and tolerates non-JSON', async () => {
    fakeServer({ 'GET /api/a': reply(404, { error: { code: 'not_found', message: 'Tidak ada.' } }) });
    await expect(fetchRaw('http://localhost/api/a')).rejects.toMatchObject({ message: 'Tidak ada.' });
    globalThis.fetch = (() => Promise.resolve(new Response('<html>', { status: 500 }))) as typeof fetch;
    await expect(fetchRaw('/api/b')).rejects.toMatchObject({ status: 500 });
    globalThis.fetch = (() => Promise.resolve(new Response('ok', { status: 200 }))) as typeof fetch;
    await expect((await fetchRaw('/api/c')).text()).resolves.toBe('ok');
  });

  it('builds media URLs with escaped segments', () => {
    expect(mediaUrl('pantai juli', 'keyframes/a b.jpg')).toBe('/media/pantai%20juli/keyframes/a%20b.jpg');
  });
});
