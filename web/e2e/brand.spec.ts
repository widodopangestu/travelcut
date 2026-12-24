import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { expect, test, type Page } from '@playwright/test';

function watchConsole(page: Page, expected: RegExp[] = []) {
  const errors: string[] = [];
  const add = (text: string) => {
    if (!expected.some((e) => e.test(text))) errors.push(text);
  };
  page.on('console', (m) => {
    if (m.type() === 'error') add(m.text());
  });
  page.on('pageerror', (e) => add(e.message));
  page.on('response', (r) => {
    if (r.status() >= 400) add(`${r.status()} ${new URL(r.url()).pathname}`);
  });
  return errors;
}

async function noSideScroll(page: Page) {
  const wide = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(wide).toBeLessThanOrEqual(1);
}

function ffmpeg(args: string[]) {
  execFileSync('ffmpeg', ['-hide_banner', '-nostdin', '-y', '-loglevel', 'error', ...args]);
}

// A fictional orange logo with a transparent border.
function makeLogo(): string {
  const file = join(mkdtempSync(join(tmpdir(), 'travelcut-e2e-logo-')), 'logo.png');
  ffmpeg(['-f', 'lavfi', '-i', 'color=c=0xFF8000:s=300x120,format=rgba,pad=320:140:10:10:color=0x00000000', '-frames:v', '1', file]);
  return file;
}

// "Speech" (a 1 kHz tone switching on and off) over quiet hiss, after one second of hiss alone.
function makeRecording(): string {
  const file = join(mkdtempSync(join(tmpdir(), 'travelcut-e2e-narasi-')), 'sambutan.wav');
  ffmpeg([
    '-f',
    'lavfi',
    '-i',
    'aevalsrc=0.3*sin(2*PI*1000*t)*gt(t\\,1)*gt(sin(2*PI*2*t)\\,-0.3)+0.01*(random(0)-0.5):s=48000:d=5',
    file,
  ]);
  return file;
}

test('Brand: logo, font tanpa lisensi ditolak, font berlisensi dipakai', async ({ page, context }) => {
  await context.addInitScript(() => localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: true })));
  // The refused font is an expected 422.
  const errors = watchConsole(page, [/^422 \/api\/brand\/font(_license)?$/, /status of 422/]);

  await page.goto('/');
  await page.getByRole('navigation', { name: 'Menu utama' }).getByRole('link', { name: 'Brand' }).click();
  await expect(page.getByRole('heading', { name: 'Brand channel', level: 1 })).toBeVisible();
  await noSideScroll(page);

  const logo = page.getByLabel('Logo', { exact: true });
  await expect(logo.getByText('Belum ada')).toBeVisible();
  await logo.getByLabel('File Logo').setInputFiles(makeLogo());
  await expect(logo.getByAltText('Pratinjau Logo')).toBeVisible();
  await expect(logo.getByText('Ada', { exact: true })).toBeVisible();

  // A font with no licence file never reaches the brand folder.
  const form = page.getByRole('form', { name: 'Tambah font' });
  const fontFile = { name: 'ContohSans.ttf', mimeType: 'font/ttf', buffer: Buffer.from('bukan font sungguhan, contoh fiktif') };
  await form.getByLabel('File font (.ttf/.otf)').setInputFiles(fontFile);
  await form.getByRole('button', { name: 'Tambah font' }).click();
  await expect(page.getByRole('alert')).toContainText('Font tanpa file lisensi ditolak');

  // A licence that is not a free one is refused by the server.
  await form.getByLabel('File lisensi (OFL.txt)').setInputFiles({ name: 'LICENSE.txt', mimeType: 'text/plain', buffer: Buffer.from('Hanya untuk pemakaian pribadi.') });
  await form.getByRole('button', { name: 'Tambah font' }).click();
  await expect(page.getByText(/tidak dikenali sebagai lisensi bebas|ditolak/).first()).toBeVisible();
  await expect(page.getByRole('list', { name: 'Daftar font' })).toHaveCount(0);

  // With the OFL text it is kept and can be the title font.
  await form.getByLabel('File lisensi (OFL.txt)').setInputFiles({
    name: 'OFL.txt',
    mimeType: 'text/plain',
    buffer: Buffer.from('Copyright contoh fiktif.\nThis Font Software is licensed under the SIL Open Font License, Version 1.1.\n'),
  });
  await form.getByRole('button', { name: 'Tambah font' }).click();
  const fonts = page.getByRole('list', { name: 'Daftar font' });
  const row = fonts.getByRole('listitem', { name: 'Font ContohSans.ttf' });
  await expect(row).toContainText('SIL Open Font License');
  await row.getByRole('button', { name: 'Pakai untuk judul' }).click();
  await expect(row.getByText('Judul', { exact: true })).toBeVisible();
  await noSideScroll(page);

  await page.getByRole('button', { name: 'Bantuan untuk halaman ini' }).click();
  await expect(page.getByRole('dialog')).toContainText('Folder brand');
  await page.keyboard.press('Escape');

  // Leave the shared data folder as it was for the other specs.
  await page.getByRole('button', { name: 'Kembali ke font bawaan' }).click();
  await expect(page.getByText('Dipakai sekarang')).toHaveCount(0);
  await row.getByRole('button', { name: 'Hapus' }).click();
  await expect(fonts).toHaveCount(0);
  await logo.getByRole('button', { name: 'Hapus' }).click();
  await expect(logo.getByText('Belum ada')).toBeVisible();

  expect(errors).toEqual([]);
});

test('Narasi & Warna: unggah rekaman, ganti filter, hapus', async ({ page, context, request }, info) => {
  const id = `narasi-${info.project.name}`;
  const footage = mkdtempSync(join(tmpdir(), 'travelcut-e2e-footage-'));
  const created = await request.post('/api/projects', { data: { id, name: 'Pantai Narasi', inputs: [footage], theme: 'pantai' } });
  expect(created.status()).toBe(201);
  await context.addInitScript(() => localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: true })));
  const errors = watchConsole(page);

  await page.goto(`/proyek/${id}`);
  await page.getByRole('link', { name: 'Narasi & Warna' }).click();
  await expect(page.getByRole('heading', { name: 'Narasi & Warna', level: 1 })).toBeVisible();
  await expect(page.getByText('Belum ada narasi')).toBeVisible();
  // localhost is a secure context: recording is offered.
  await expect(page.getByRole('button', { name: '● Mulai rekam' })).toBeVisible();
  // No analysis yet: the colour panel says what to run first.
  await expect(page.getByText('Belum ada profil warna')).toBeVisible();
  await noSideScroll(page);

  await page.getByLabel('Untuk bagian').selectOption('penutup');
  await page.getByLabel('Catatan (opsional)').fill('salam penutup');
  const recording = makeRecording();
  expect(existsSync(recording)).toBe(true);
  await page.getByLabel('File rekaman').setInputFiles(recording);
  const take = page.getByRole('listitem', { name: /^Narasi penutup-/ });
  await expect(take).toContainText('Penutup', { timeout: 60_000 });
  await expect(take).toContainText('“salam penutup”');
  await expect(take).toContainText('0:05');
  await expect(take.getByText('Belum ditempatkan')).toBeVisible();
  // Without a plan there is nowhere to place it yet.
  await expect(page.getByText('Rencana edit belum ada')).toBeVisible();
  await expect(take.locator('audio')).toHaveAttribute('src', new RegExp(`^/media/${id}/narration/penutup-\\d+\\.wav$`));
  const wav = await request.get((await take.locator('audio').getAttribute('src')) ?? '');
  expect(wav.status()).toBe(200);
  expect((await wav.body()).subarray(0, 4).toString()).toBe('RIFF');

  await take.getByLabel('Peredam noise').selectOption('tanpa');
  await expect(take.getByLabel('Peredam noise')).toHaveValue('tanpa');
  await expect(take.getByText('Memproses ulang…')).toHaveCount(0, { timeout: 60_000 });
  await noSideScroll(page);

  await take.getByRole('button', { name: 'Hapus' }).click();
  await page.getByRole('alertdialog').getByRole('button', { name: 'Hapus' }).click();
  await expect(page.getByText('Belum ada narasi')).toBeVisible();

  await page.getByRole('button', { name: 'Bantuan untuk halaman ini' }).click();
  await expect(page.getByRole('dialog')).toContainText('Merekam narasi');

  expect(errors).toEqual([]);
});
