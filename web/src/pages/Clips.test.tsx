import { fireEvent, screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import type { Scene } from '../api/types';
import { allStages, project } from '../test/data';
import { fakeServer, FakeSocket } from '../test/fakeServer';
import { renderApp } from '../test/render';
import { filterScenes } from './Clips';

const clip = (id: string, file: string) => ({
  id,
  source_path: `/footage/${file}`,
  duration_s: 75,
  width: 1920,
  height: 1080,
  fps: 30,
  rotation: 0 as const,
  has_audio: true,
  proxy_path: `proxy/${id}.mp4`,
  device: 'HP',
});

const scene = (over: Partial<Scene>): Scene => ({
  id: 's1',
  clip_id: 'a',
  start_s: 0,
  end_s: 10,
  keyframes: [{ time_s: 2, path: 'keyframes/a-1.jpg' }],
  description: 'Anak bermain pasir',
  category: 'reaksi',
  scores: { beauty: 7, family: 9, moment: 8 },
  issues: [],
  ...over,
});

describe('Clips & scenes', () => {
  beforeEach(() => FakeSocket.reset());

  it('filters scenes', () => {
    const list = [scene({ id: '1' }), scene({ id: '2', starred: true }), scene({ id: '3', issues: [{ type: 'goyang', severity: 'berat' }] })];
    expect(filterScenes(list, 'semua')).toHaveLength(3);
    expect(filterScenes(list, 'bintang').map((s) => s.id)).toEqual(['2']);
    expect(filterScenes(list, 'masalah').map((s) => s.id)).toEqual(['3']);
  });

  it('points to the pipeline before ingest', async () => {
    fakeServer({ 'GET /api/projects/pantai-juli': { project: project(), stages: allStages([]), renders: [] } });
    renderApp('/proyek/pantai-juli/klip');
    expect(await screen.findByText('Belum ada klip.')).toBeInTheDocument();
    expect(screen.getByRole('link', { name: 'Buka Pipeline' })).toHaveAttribute('href', '/proyek/pantai-juli');
  });

  it('shows clips, scenes and a clickable transcript', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli': { project: project(), stages: allStages(['ingest', 'transcribe', 'analyze']), renders: [] },
      'GET /api/projects/pantai-juli/clips': { schema_version: 1, clips: [clip('a', 'VID_A.mp4'), clip('b', 'VID_B.mp4')] },
      'GET /api/projects/pantai-juli/scenes': {
        schema_version: 1,
        scenes: [
          scene({ id: 'a1' }),
          scene({ id: 'a2', start_s: 10, end_s: 20, starred: true, category: 'establishing', issues: [{ type: 'goyang', severity: 'ringan', detail: 'Goyang sedang' }] }),
        ],
      },
      'GET /api/projects/pantai-juli/transcript': {
        schema_version: 1,
        language: 'id',
        clips: [
          {
            clip_id: 'a',
            segments: [
              { start_s: 1, end_s: 3, text: 'ayo ke pantai', words: [{ start_s: 1, end_s: 1.5, text: 'ayo' }, { start_s: 1.5, end_s: 2, text: 'ke' }, { start_s: 2, end_s: 3, text: 'pantai' }] },
              { start_s: 5, end_s: 6, text: 'wah indah' },
            ],
          },
        ],
      },
    });
    renderApp('/proyek/pantai-juli/klip');
    const list = await screen.findByRole('navigation', { name: 'Daftar klip' });
    expect(within(list).getAllByRole('button')).toHaveLength(2);
    expect(within(list).getByText(/1 masalah/)).toBeInTheDocument();

    const video = document.querySelector('video') as HTMLVideoElement;
    expect(video.getAttribute('src')).toBe('/media/pantai-juli/proxy/a.mp4');
    await userEvent.click(screen.getByRole('button', { name: 'pantai' }));
    expect(video.currentTime).toBe(2);
    expect(screen.getByRole('button', { name: 'pantai' })).toHaveClass('font-semibold');
    await userEvent.click(screen.getByRole('button', { name: '0:05' }));
    expect(video.currentTime).toBe(5);
    fireEvent.timeUpdate(video);

    expect(screen.getAllByRole('listitem').filter((li) => li.textContent?.includes('Anak bermain pasir'))).toHaveLength(2);
    expect(screen.getByText('Goyang')).toBeInTheDocument();
    expect(screen.getAllByText('Keluarga 9', { exact: false })).toHaveLength(2);
    await userEvent.click(screen.getByRole('button', { name: 'Putar scene mulai 0:10' }));
    expect(video.currentTime).toBe(10);

    await userEvent.selectOptions(screen.getByLabelText('Tampilkan'), 'bintang');
    expect(screen.getAllByLabelText('Berbintang')).toHaveLength(1);
    expect(screen.queryByText('Reaksi')).not.toBeInTheDocument();

    // Second clip: no scenes and no speech.
    await userEvent.click(within(list).getByText(/VID_B/));
    expect(await screen.findByText('Tidak ada ucapan di klip ini.')).toBeInTheDocument();
    expect(screen.getByText('Belum ada scene untuk klip ini.')).toBeInTheDocument();
    await waitFor(() => expect((document.querySelector('video') as HTMLVideoElement).getAttribute('src')).toBe('/media/pantai-juli/proxy/b.mp4'));
  });

  it('says when transcription has not run yet', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli': { project: project(), stages: allStages(['ingest']), renders: [] },
      'GET /api/projects/pantai-juli/clips': { schema_version: 1, clips: [{ ...clip('a', 'A.mp4'), proxy_path: undefined }] },
    });
    renderApp('/proyek/pantai-juli/klip');
    expect(await screen.findByText(/Belum ditranskripsi/)).toBeInTheDocument();
    expect(screen.getByText(/Proxy belum ada/)).toBeInTheDocument();
  });
});
