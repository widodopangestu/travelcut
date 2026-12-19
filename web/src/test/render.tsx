import { render } from '@testing-library/react';
import { App, makeQueryClient } from '../App';
import { socketFactory } from './fakeServer';

// The whole app at `path`, tour already done unless asked, with a fake WebSocket.
export function renderApp(path: string, { tour = false }: { tour?: boolean } = {}) {
  localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: !tour }));
  const client = makeQueryClient();
  client.setDefaultOptions({ queries: { retry: false, staleTime: 0 } });
  return render(<App client={client} initialPath={path} events={{ socketFactory, minDelayMs: 10, maxDelayMs: 20 }} />);
}
