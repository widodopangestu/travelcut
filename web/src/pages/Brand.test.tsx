import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import type { BrandInfo } from '../api/types';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const empty: BrandInfo = {
  folder: '/data/brand',
  logo: null,
  intro: null,
  outro: null,
  end_screen: null,
  fonts: [],
  style_fonts: { title: '', body: '' },
  colors: { primary: '#1E88E5', accent: '#FFC107', text: '#FFFFFF' },
};

describe('Brand', () => {
  beforeEach(() => FakeSocket.reset());

  it('uploads and removes the logo and the intro', async () => {
    let brand = empty;
    const server = fakeServer({
      'GET /api/brand': () => brand,
      'POST /api/brand/logo': () => {
        brand = { ...brand, logo: '/media/_brand/logo.png' };
        return reply(201, brand);
      },
      'POST /api/brand/intro': () => {
        brand = { ...brand, intro: '/media/_brand/intro.mov' };
        return reply(201, brand);
      },
      'DELETE /api/brand/logo': () => {
        brand = { ...brand, logo: null };
        return brand;
      },
      'POST /api/brand/outro': reply(422, { error: { code: 'validation', message: 'Intro dan outro harus video .mov, .webm, .mp4, atau .mkv.' } }),
    });
    renderApp('/brand');
    const logo = await screen.findByLabelText('Logo', { selector: 'div' });
    expect(within(logo).getByText('Belum ada')).toBeInTheDocument();
    await userEvent.upload(within(logo).getByLabelText('File Logo'), new File(['png'], 'logo.png', { type: 'image/png' }));
    expect(await within(logo).findByAltText('Pratinjau Logo')).toHaveAttribute('src', expect.stringContaining('/media/_brand/logo.png'));

    const intro = screen.getByLabelText('Intro animasi', { selector: 'div' });
    await userEvent.upload(within(intro).getByLabelText('File Intro animasi'), new File(['mov'], 'Intro.MOV', { type: 'video/quicktime' }));
    await waitFor(() => expect(server.find('POST', '/api/brand/intro')).toHaveLength(1));
    expect(server.find('POST', '/api/brand/intro')[0]!.query.get('ext')).toBe('mov');
    expect(await within(intro).findByLabelText('Pratinjau Intro animasi')).toBeInTheDocument();

    const outro = screen.getByLabelText('Outro (latar end screen)', { selector: 'div' });
    await userEvent.upload(within(outro).getByLabelText('File Outro (latar end screen)'), new File(['x'], 'outro.gif', { type: 'image/gif' }), {
      applyAccept: false,
    });
    expect(await within(outro).findByText(/harus video .mov/)).toBeInTheDocument();

    await userEvent.click(within(logo).getByRole('button', { name: 'Hapus' }));
    expect(await within(logo).findByText('Belum ada')).toBeInTheDocument();
    // The palette from style.yaml.
    expect(screen.getByText('#FFC107')).toBeInTheDocument();
  });

  it('adds a font only together with its licence and uses it for titles', async () => {
    let brand = empty;
    const server = fakeServer({
      'GET /api/brand': () => brand,
      'POST /api/brand/font_license': reply(201, empty),
      'POST /api/brand/font': (c) => {
        brand = {
          ...brand,
          fonts: [
            { name: c.query.get('name') ?? '', license: 'SIL Open Font License', license_file: 'Nunito-Black.license.txt', usable: true, problem: '' },
            { name: 'Toko.ttf', license: '', license_file: '', usable: false, problem: 'Font Toko.ttf tidak punya file lisensi.' },
          ],
        };
        return reply(201, brand);
      },
      'PUT /api/settings': (c) => {
        brand = { ...brand, style_fonts: { title: 'Nunito-Black.ttf', body: '' } };
        return { saved: c.body };
      },
      'GET /api/settings': { config: {}, style: {} },
    });
    renderApp('/brand');
    const form = await screen.findByRole('form', { name: 'Tambah font' });
    await userEvent.upload(within(form).getByLabelText('File font (.ttf/.otf)'), new File(['font'], 'Nunito-Black.ttf'));
    await userEvent.click(within(form).getByRole('button', { name: 'Tambah font' }));
    expect(await screen.findByRole('alert')).toHaveTextContent('Font tanpa file lisensi ditolak');
    expect(server.find('POST', '/api/brand/font')).toHaveLength(0);

    await userEvent.upload(within(form).getByLabelText('File lisensi (OFL.txt)'), new File(['SIL OPEN FONT LICENSE'], 'OFL.txt'));
    await userEvent.click(within(form).getByRole('button', { name: 'Tambah font' }));
    await waitFor(() => expect(server.find('POST', '/api/brand/font')).toHaveLength(1));
    // The licence goes first, named after the font.
    expect(server.calls.findIndex((c) => c.path === '/api/brand/font_license')).toBeLessThan(
      server.calls.findIndex((c) => c.path === '/api/brand/font'),
    );
    expect(server.find('POST', '/api/brand/font_license')[0]!.query.get('font')).toBe('Nunito-Black.ttf');

    const list = await screen.findByRole('list', { name: 'Daftar font' });
    const refused = within(list).getByRole('listitem', { name: 'Font Toko.ttf' });
    expect(refused).toHaveTextContent('Ditolak');
    expect(within(refused).queryByRole('button', { name: 'Pakai untuk judul' })).not.toBeInTheDocument();
    const nunito = within(list).getByRole('listitem', { name: 'Font Nunito-Black.ttf' });
    await userEvent.click(within(nunito).getByRole('button', { name: 'Pakai untuk judul' }));
    await waitFor(() => expect(server.find('PUT', '/api/settings')[0]?.body).toEqual({ style: { fonts: { title: 'Nunito-Black.ttf' } } }));
    // Regression: the brand list follows the saved settings at once.
    expect(await within(nunito).findByText('Judul')).toBeInTheDocument();
    expect(screen.getByText(/Dipakai sekarang/)).toHaveTextContent('judul Nunito-Black.ttf');
  });

  it('refuses a file that is not a font', async () => {
    fakeServer({ 'GET /api/brand': empty });
    renderApp('/brand');
    const form = await screen.findByRole('form', { name: 'Tambah font' });
    await userEvent.upload(within(form).getByLabelText('File font (.ttf/.otf)'), new File(['x'], 'font.woff2'), { applyAccept: false });
    await userEvent.click(within(form).getByRole('button', { name: 'Tambah font' }));
    expect(await screen.findByRole('alert')).toHaveTextContent('Pilih file font .ttf atau .otf.');
  });
});
