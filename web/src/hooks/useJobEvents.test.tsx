import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import { act, renderHook, waitFor } from '@testing-library/react';
import type { ReactNode } from 'react';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import { FakeSocket, socketFactory } from '../test/fakeServer';
import { nextDelay, useJobEvents, wsUrl } from './useJobEvents';

function setup() {
  const client = new QueryClient();
  const invalidate = vi.spyOn(client, 'invalidateQueries');
  const wrapper = ({ children }: { children: ReactNode }) => <QueryClientProvider client={client}>{children}</QueryClientProvider>;
  const hook = renderHook(() => useJobEvents({ socketFactory, url: 'ws://x/ws', minDelayMs: 10, maxDelayMs: 40 }), { wrapper });
  return { ...hook, invalidate };
}

describe('useJobEvents', () => {
  beforeEach(() => FakeSocket.reset());

  it('builds the socket URL from the page', () => {
    expect(wsUrl({ protocol: 'https:', host: '192.168.1.20:8080' })).toBe('wss://192.168.1.20:8080/ws');
    expect(wsUrl({ protocol: 'http:', host: 'localhost:8080' })).toBe('ws://localhost:8080/ws');
  });

  it('backs off up to a limit', () => {
    expect([0, 1, 2, 3, 10].map((a) => nextDelay(a, 1000, 15000))).toEqual([1000, 2000, 4000, 8000, 15000]);
  });

  it('keeps the newest event per project and refreshes data', () => {
    const { result, invalidate } = setup();
    const socket = FakeSocket.latest();
    expect(socket?.url).toBe('ws://x/ws');
    expect(result.current.state).toBe('menghubungkan');
    act(() => socket?.open());
    expect(result.current.state).toBe('tersambung');
    invalidate.mockClear();

    act(() => socket?.send({ type: 'hello', version: '0.1.0' }));
    act(() => socket?.onmessage?.({ data: 'bukan json' } as MessageEvent<string>));
    expect(result.current.latest).toEqual({});

    act(() => socket?.send({ type: 'progress', project: 'a', job_id: 'j', stage: 'ingest', percent: 10 }));
    expect(result.current.latest.a?.percent).toBe(10);
    expect(invalidate).not.toHaveBeenCalled();

    act(() => socket?.send({ type: 'progress', project: 'a', job_id: 'j', stage: 'transcribe', percent: 20 }));
    expect(invalidate).toHaveBeenCalledWith({ queryKey: ['project', 'a'] });

    invalidate.mockClear();
    act(() => socket?.send({ type: 'job', project: 'a', job_id: 'j', stage: 'transcribe', status: 'selesai', percent: 100 }));
    expect(invalidate).toHaveBeenCalledWith({ queryKey: ['projects'] });
    expect(result.current.latest.a?.status).toBe('selesai');
  });

  it('reconnects after the connection drops and stops on unmount', async () => {
    const { result, unmount } = setup();
    const first = FakeSocket.latest();
    act(() => first?.open());
    act(() => first?.close());
    expect(result.current.state).toBe('terputus');
    await waitFor(() => expect(FakeSocket.instances.length).toBe(2));
    const second = FakeSocket.latest();
    act(() => second?.open());
    expect(result.current.state).toBe('tersambung');
    act(() => second?.onerror?.());
    expect(second?.closed).toBe(true);
    unmount();
    const count = FakeSocket.instances.length;
    await new Promise((r) => setTimeout(r, 60));
    expect(FakeSocket.instances.length).toBe(count);
  });
});
