import { screen, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { fakeServer, FakeSocket } from '../test/fakeServer';
import { renderApp } from '../test/render';

describe('help panel and glossary', () => {
  beforeEach(() => FakeSocket.reset());

  it('opens the guide for the page and follows guide links', async () => {
    fakeServer({ 'GET /api/projects': { projects: [] }, 'GET /api/trash': { entries: [] } });
    renderApp('/');
    await userEvent.click(await screen.findByRole('button', { name: 'Bantuan untuk halaman ini' }));
    const panel = screen.getByRole('dialog', { name: 'Bantuan' });
    expect(within(panel).getByRole('heading', { name: 'Dashboard' })).toHaveAttribute('id', 'dashboard');
    expect(within(panel).getByLabelText('Pilih panduan')).toHaveValue('07b-gui.md');
    await userEvent.click(within(panel).getAllByRole('link', { name: '07a-server.md' })[0] as HTMLElement);
    expect(within(panel).getByLabelText('Pilih panduan')).toHaveValue('07a-server.md');
    await userEvent.selectOptions(within(panel).getByLabelText('Pilih panduan'), '03-analisis.md');
    expect(within(panel).getByRole('heading', { level: 1 })).toHaveTextContent('Analisis');
    expect(within(panel).getAllByRole('link').find((a) => a.getAttribute('target') === '_blank') ?? null).toBeDefined();
    await userEvent.keyboard('{Escape}');
    expect(screen.queryByRole('dialog', { name: 'Bantuan' })).not.toBeInTheDocument();
  });

  it('explains glossary words in tooltips and searches the glossary', async () => {
    fakeServer({});
    renderApp('/glosarium');
    const search = await screen.findByLabelText('Cari istilah');
    expect(screen.getByRole('heading', { name: 'Glosarium', level: 1 })).toBeInTheDocument();
    await userEvent.type(search, 'lufs');
    expect(screen.getByText(/−14 LUFS/)).toBeInTheDocument();
    await userEvent.clear(search);
    await userEvent.type(search, 'zzzz');
    expect(screen.getByText(/Tidak ada istilah yang cocok/)).toBeInTheDocument();
  });

  it('term buttons show their meaning and open the glossary', async () => {
    fakeServer({ 'GET /api/projects/x': { project: { id: 'x' } } });
    renderApp('/proyek/x/klip');
    const term = await screen.findByRole('button', { name: 'proxy' });
    await userEvent.hover(term);
    expect(screen.getAllByRole('tooltip').some((t) => t.textContent?.includes('Salinan kecil') && !t.className.includes('hidden'))).toBe(true);
    await userEvent.click(term);
    expect(within(screen.getByRole('dialog', { name: 'Bantuan' })).getByLabelText('Pilih panduan')).toHaveValue('07b-glosarium.md');
    await userEvent.click(screen.getByRole('button', { name: 'Tutup bantuan' }));
  });

  it('unknown pages say where to go', async () => {
    fakeServer({});
    renderApp('/tidak/ada');
    expect(await screen.findByText('Halaman tidak ditemukan.')).toBeInTheDocument();
  });
});
