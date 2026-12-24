import { useEffect, useRef, useState } from 'react';
import { useQueryClient } from '@tanstack/react-query';
import { keys } from '../api/queries';
import type { JobEvent } from '../api/types';

export type ConnectionState = 'menghubungkan' | 'tersambung' | 'terputus';

export interface JobEventsOptions {
  // For tests: a WebSocket constructor and the URL.
  socketFactory?: (url: string) => WebSocket;
  url?: string;
  // Reconnect delay grows from minDelayMs, doubling, up to maxDelayMs.
  minDelayMs?: number;
  maxDelayMs?: number;
}

export function wsUrl(location: Pick<Location, 'protocol' | 'host'> = window.location): string {
  return `${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/ws`;
}

export function nextDelay(attempt: number, minDelayMs: number, maxDelayMs: number): number {
  return Math.min(maxDelayMs, minDelayMs * 2 ** Math.max(0, attempt));
}

// Live job progress from /ws. Keeps the newest event per project, refreshes the affected
// queries when a job changes state, and reconnects with back-off after the connection drops
// (server restart, laptop sleep, phone leaving Wi-Fi).
export function useJobEvents(options: JobEventsOptions = {}) {
  const client = useQueryClient();
  const [state, setState] = useState<ConnectionState>('menghubungkan');
  const [latest, setLatest] = useState<Record<string, JobEvent>>({});
  const optionsRef = useRef(options);

  useEffect(() => {
    const { socketFactory, url, minDelayMs = 1000, maxDelayMs = 15000 } = optionsRef.current;
    let socket: WebSocket | undefined;
    let timer: ReturnType<typeof setTimeout> | undefined;
    let attempt = 0;
    let closed = false;
    const lastStage = new Map<string, string | undefined>();

    const connect = () => {
      setState('menghubungkan');
      const target = url ?? wsUrl();
      socket = socketFactory ? socketFactory(target) : new WebSocket(target);
      socket.onopen = () => {
        attempt = 0;
        setState('tersambung');
        // Anything may have changed while we were away.
        void client.invalidateQueries();
      };
      socket.onmessage = (message: MessageEvent<string>) => {
        let event: JobEvent;
        try {
          event = JSON.parse(message.data) as JobEvent;
        } catch {
          return;
        }
        if (event.type === 'hello' || !event.project) {
          return;
        }
        const project = event.project;
        setLatest((current) => ({ ...current, [project]: event }));
        // A new stage started: the previous one finished and wrote its results.
        const stageChanged = lastStage.has(project) && lastStage.get(project) !== event.stage;
        lastStage.set(project, event.stage);
        if (stageChanged) {
          void client.invalidateQueries({ queryKey: keys.project(project) });
        }
        if (event.type === 'job') {
          void client.invalidateQueries({ queryKey: keys.project(project) });
          void client.invalidateQueries({ queryKey: keys.projects });
          void client.invalidateQueries({ queryKey: ['jobs'] });
        }
      };
      socket.onclose = () => {
        if (closed) {
          return;
        }
        setState('terputus');
        timer = setTimeout(connect, nextDelay(attempt++, minDelayMs, maxDelayMs));
      };
      socket.onerror = () => socket?.close();
    };
    connect();
    return () => {
      closed = true;
      clearTimeout(timer);
      socket?.close();
    };
  }, [client]);

  return { state, latest };
}
