import { spawn, type ChildProcess } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

// Ports of the two test servers (one per browser project).
export const PORTS = { desktop: 18091, 'hp-375': 18092 } as const;

const binary = process.env.TRAVELCUT_SERVER_BIN ?? resolve(import.meta.dirname, '../../build/linux-release/src/travelcut-server');
const dist = resolve(import.meta.dirname, '../dist');

// Started here rather than with Playwright's webServer: that one first probes the port, and on
// WSL2 with mirrored networking a connection to a closed localhost port hangs instead of being
// refused. Waiting for the server's own "siap" line works everywhere.
function start(port: number): Promise<{ child: ChildProcess; dataDir: string }> {
  const dataDir = mkdtempSync(join(tmpdir(), 'travelcut-e2e-'));
  // The working folder has no samples/, so the developer's own footage is never offered.
  const child = spawn(binary, ['--data-dir', join(dataDir, 'data'), '--port', String(port), '--web-dir', dist], {
    cwd: dataDir,
    stdio: ['ignore', 'pipe', 'pipe'],
  });
  return new Promise((resolveStart, reject) => {
    let output = '';
    const timer = setTimeout(() => reject(new Error(`travelcut-server :${port} tidak siap dalam 60 detik:\n${output}`)), 60_000);
    const onData = (chunk: Buffer) => {
      output += chunk.toString();
      if (output.includes('siap')) {
        clearTimeout(timer);
        resolveStart({ child, dataDir });
      }
    };
    child.stdout?.on('data', onData);
    child.stderr?.on('data', onData);
    child.on('error', (e) => reject(new Error(`travelcut-server tidak bisa dijalankan (${binary}): ${e.message}`)));
    child.on('exit', (code) => reject(new Error(`travelcut-server :${port} berhenti (kode ${code}):\n${output}`)));
  });
}

// Data folder of each project's server, for specs that prepare files the UI cannot make on its own.
export const dataDirEnv = (project: string) => `TRAVELCUT_E2E_DATA_${project.replace(/[^a-z0-9]/gi, '_').toUpperCase()}`;

export default async function globalSetup() {
  const servers = await Promise.all(Object.values(PORTS).map((p) => start(p)));
  Object.keys(PORTS).forEach((name, i) => {
    const server = servers[i];
    if (server) {
      process.env[dataDirEnv(name)] = join(server.dataDir, 'data');
    }
  });
  return async () => {
    for (const { child, dataDir } of servers) {
      const exited = new Promise((r) => child.once('exit', r));
      child.kill('SIGTERM');
      await Promise.race([exited, new Promise((r) => setTimeout(r, 10_000))]);
      child.kill('SIGKILL');
      rmSync(dataDir, { recursive: true, force: true });
    }
  };
}
