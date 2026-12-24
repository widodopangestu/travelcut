import { defineConfig, devices } from '@playwright/test';
import { PORTS } from './e2e/servers';

// Each browser gets its own travelcut-server with an empty data folder (see e2e/servers.ts),
// so both start at the first-run tour. No GPU, internet or Ollama needed: the flow stops after
// "Impor footage".
export default defineConfig({
  testDir: 'e2e',
  globalSetup: './e2e/servers.ts',
  timeout: 180_000,
  expect: { timeout: 15_000 },
  fullyParallel: false,
  workers: 1,
  retries: process.env.CI ? 1 : 0,
  reporter: process.env.CI ? [['list'], ['html', { open: 'never' }]] : 'list',
  use: { trace: 'retain-on-failure', screenshot: 'only-on-failure', locale: 'id-ID' },
  projects: [
    {
      name: 'desktop',
      use: { ...devices['Desktop Chrome'], viewport: { width: 1366, height: 768 }, baseURL: `http://127.0.0.1:${PORTS.desktop}` },
    },
    {
      name: 'hp-375',
      use: {
        ...devices['Desktop Chrome'],
        viewport: { width: 375, height: 740 },
        isMobile: true,
        hasTouch: true,
        baseURL: `http://127.0.0.1:${PORTS['hp-375']}`,
      },
    },
  ],
});
