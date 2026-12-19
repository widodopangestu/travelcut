import { execFileSync } from 'node:child_process';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { expect, test, type Page } from '@playwright/test';

function watchConsole(page: Page) {
  const errors: string[] = [];
  page.on('console', (m) => {
    if (m.type() === 'error') errors.push(m.text());
  });
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('response', (r) => {
    if (r.status() >= 400) errors.push(`${r.status()} ${new URL(r.url()).pathname}`);
  });
  return errors;
}

async function noSideScroll(page: Page) {
  const wide = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(wide).toBeLessThanOrEqual(1);
}

// A fictional 120 BPM song: a short ping on every beat over a quiet tone.
function makeSong(title: string): string {
  const folder = mkdtempSync(join(tmpdir(), 'travelcut-e2e-lagu-'));
  const file = join(folder, `${title}.wav`);
  execFileSync('ffmpeg', [
    '-hide_banner',
    '-nostdin',
    '-y',
    '-loglevel',
    'error',
    '-f',
    'lavfi',
    '-i',
    'aevalsrc=0.8*sin(2*PI*880*t)*exp(-40*mod(t\\,0.5))+0.1*sin(2*PI*220*t):s=22050:d=10',
    '-metadata',
    `title=${title}`,
    file,
  ]);
  return file;
}

test('Bank Musik: impor, lisensi, stok per mood, dan saran lagu', async ({ page, context, request }, info) => {
  // No Ollama in tests: an address that never resolves makes every AI call fail at once, so the
  // labels and suggestions come from the measurements and the mood list.
  const settings = await request.put('/api/settings', { data: { config: { ollama: { url: 'http://ollama.invalid:11434' } } } });
  expect(settings.status()).toBe(200);
  await context.addInitScript(() => localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: true })));
  const errors = watchConsole(page);
  const title = `Ombak Contoh ${info.project.name}`;
  const id = `ombak-contoh-${info.project.name}`;

  await page.goto('/');
  await page.getByRole('navigation', { name: 'Menu utama' }).getByRole('link', { name: 'Musik' }).click();
  await expect(page.getByRole('heading', { name: 'Bank Musik', level: 1 })).toBeVisible();
  await expect(page.getByText('Belum ada lagu')).toBeVisible();
  const stock = page.getByRole('list', { name: 'Stok lagu per mood' });
  await expect(stock.getByLabel(/^Pantai ceria: 0 siap dipakai; patokan 3$/)).toBeAttached();
  await noSideScroll(page);

  // Upload: the song goes to the inbox, is processed, and lands in the table as incomplete.
  const inbox = page.getByRole('region', { name: 'Tambah lagu' });
  await inbox.getByLabel('Pilih file lagu atau bukti lisensi').setInputFiles(makeSong(title));
  await expect(page.getByText(/Impor lagu: 1 lagu baru masuk Bank Musik/)).toBeVisible({ timeout: 60_000 });
  const list = page.getByRole('region', { name: /Daftar lagu/ });
  const row = list.getByRole('row', { name: new RegExp(title) });
  await expect(row).toContainText('120');
  await expect(row).toContainText('Belum lengkap');
  await noSideScroll(page);

  // Detail: player, measurements, and the license form.
  await row.getByRole('button', { name: title }).click();
  const detail = page.getByRole('region', { name: title });
  await expect(detail.getByRole('slider')).toBeVisible();
  await expect(detail).toContainText('120 BPM');
  await expect(detail.locator('audio')).toHaveAttribute('src', `/media/_musik/${id}.wav`);
  const license = detail.getByRole('form', { name: `Lisensi ${title}` });
  await expect(license).toContainText('Yang masih kurang: sumber, jenis lisensi, URL halaman sumber, file bukti, teks kredit');
  await license.getByLabel('Sumber').selectOption('pixabay');
  await license.getByLabel('Jenis lisensi').fill('Pixabay Content License');
  await license.getByLabel('URL halaman lagu').fill('https://contoh.example/ombak');
  await license.getByRole('button', { name: 'Isi dari judul, sumber, dan lisensi' }).click();
  await expect(license.getByLabel(/Teks kredit/)).toHaveValue(new RegExp(`"${title}"`));
  await license.getByRole('button', { name: 'Simpan lisensi' }).click();
  await expect(license.getByText('Lisensi tersimpan.')).toBeVisible();
  await expect(license).toContainText('Yang masih kurang: file bukti');
  await license.getByLabel('File bukti lisensi').setInputFiles({
    name: 'bukti.txt',
    mimeType: 'text/plain',
    buffer: Buffer.from('Bukti lisensi (contoh fiktif)'),
  });
  await expect(license.getByRole('link', { name: `${id}.lisensi.txt` })).toBeVisible();
  await expect(row).toContainText('Siap dipakai');
  await noSideScroll(page);

  // The user's mood choice counts in the stock at once.
  const moods = detail.getByRole('form', { name: `Mood ${title}` });
  for (const box of await moods.getByRole('group', { name: /^Mood/ }).getByRole('checkbox').all()) {
    await box.uncheck();
  }
  await moods.getByLabel('Pantai ceria').check();
  await moods.getByRole('button', { name: 'Simpan mood' }).click();
  await expect(moods.getByText('Dikoreksi pengguna')).toBeVisible();
  await expect(stock.getByLabel(/^Pantai ceria: 1 siap dipakai; patokan 3$/)).toBeAttached();

  // Suggestions from the mood list (the AI is not reachable here).
  const suggestions = page.getByRole('region', { name: 'Saran lagu yang perlu dicari' });
  await suggestions.getByRole('button', { name: 'Buat saran' }).click();
  await expect(suggestions).toContainText('Dari daftar mood', { timeout: 60_000 });
  await expect(suggestions).toContainText('Gunung tenang');
  await expect(suggestions).toContainText('Kata kunci');
  await noSideScroll(page);

  // Help panel of the page.
  await page.getByRole('button', { name: 'Bantuan untuk halaman ini' }).click();
  await expect(page.getByRole('dialog')).toContainText('Halaman Bank Musik');

  expect(errors).toEqual([]);
});
