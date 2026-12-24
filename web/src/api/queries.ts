import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api, call, fetchRaw } from './client';
import type {
  BrandInfo,
  BrandKind,
  Brief,
  Config,
  Costs,
  Job,
  KidsRating,
  LocationLibrary,
  MusicTrackChange,
  NarrationSlot,
  NarrationTake,
  NoiseFilter,
  Project,
  ProjectStatus,
  ShotList,
  Theme,
  VideoFormat,
} from './types';

export const keys = {
  projects: ['projects'] as const,
  project: (id: string) => ['project', id] as const,
  clips: (id: string) => ['project', id, 'clips'] as const,
  scenes: (id: string) => ['project', id, 'scenes'] as const,
  transcript: (id: string) => ['project', id, 'transcript'] as const,
  log: (id: string) => ['project', id, 'log'] as const,
  jobs: (project?: string) => ['jobs', project ?? 'semua'] as const,
  settings: ['settings'] as const,
  doctor: ['doctor'] as const,
  server: ['server'] as const,
  music: ['music'] as const,
  sample: ['sample'] as const,
  browse: (path: string) => ['browse', path] as const,
  brief: (id: string) => ['project', id, 'brief'] as const,
  shotlist: (id: string) => ['project', id, 'shotlist'] as const,
  gapReport: (id: string) => ['project', id, 'gap-report'] as const,
  shotTemplates: ['shot-templates'] as const,
  manual: (id: string) => ['project', id, 'manual'] as const,
  narration: (id: string) => ['project', id, 'narration'] as const,
  color: (id: string) => ['project', id, 'color'] as const,
  brand: ['brand'] as const,
};

export function useProjects() {
  return useQuery({ queryKey: keys.projects, queryFn: () => call(api.GET('/api/projects')) });
}

export function useProject(id: string) {
  return useQuery({
    queryKey: keys.project(id),
    queryFn: () => call(api.GET('/api/projects/{id}', { params: { path: { id } } })),
  });
}

// Project data files appear only after their stage ran: "not found" is a normal state there.
function optional<T>(promise: Promise<T>): Promise<T | null> {
  return promise.catch((e: unknown) => {
    if (e instanceof Error && 'status' in e && (e as { status: number }).status === 404) {
      return null;
    }
    throw e;
  });
}

// `enabled`: only ask once the stage that writes it has run (avoids expected 404s).
export function useClips(id: string, enabled = true) {
  return useQuery({
    enabled,
    queryKey: keys.clips(id),
    queryFn: () => optional(call(api.GET('/api/projects/{id}/clips', { params: { path: { id } } }))),
  });
}

// `enabled`: only ask once the stage that writes it has run (avoids expected 404s).
export function useScenes(id: string, enabled = true) {
  return useQuery({
    enabled,
    queryKey: keys.scenes(id),
    queryFn: () => optional(call(api.GET('/api/projects/{id}/scenes', { params: { path: { id } } }))),
  });
}

// `enabled`: only ask once the stage that writes it has run (avoids expected 404s).
export function useTranscript(id: string, enabled = true) {
  return useQuery({
    enabled,
    queryKey: keys.transcript(id),
    queryFn: () => optional(call(api.GET('/api/projects/{id}/transcript', { params: { path: { id } } }))),
  });
}

export function useProjectLog(id: string, active: boolean) {
  return useQuery({
    queryKey: keys.log(id),
    queryFn: () => call(api.GET('/api/projects/{id}/log', { params: { path: { id }, query: { lines: 300 } } })),
    refetchInterval: active ? 2000 : false,
  });
}

export function useJobs(project?: string) {
  return useQuery({
    queryKey: keys.jobs(project),
    queryFn: () => call(api.GET('/api/jobs', { params: { query: project ? { project } : {} } })),
  });
}

export function useServerInfo() {
  return useQuery({ queryKey: keys.server, queryFn: () => call(api.GET('/api/server')), staleTime: 60_000 });
}

export function useDoctor(enabled = true) {
  return useQuery({ queryKey: keys.doctor, queryFn: () => call(api.GET('/api/system/doctor')), enabled });
}

export function useSettings() {
  return useQuery({ queryKey: keys.settings, queryFn: () => call(api.GET('/api/settings')) });
}

export function useMusic(watch = false) {
  return useQuery({
    queryKey: keys.music,
    queryFn: () => call(api.GET('/api/music')),
    // While the Bank Musik works (or songs are still being copied into the inbox), ask again.
    refetchInterval: (query) => {
      const data = query.state.data;
      if (!watch || !data) {
        return false;
      }
      return data.job?.running || data.inbox.some((f) => f.song) ? 2000 : false;
    },
  });
}

export function useMusicTask() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (task: { kind: 'impor' } | { kind: 'saran' } | { kind: 'label'; track: string }) => {
      if (task.kind === 'impor') {
        return call(api.POST('/api/music/import'));
      }
      if (task.kind === 'saran') {
        return call(api.POST('/api/music/suggestions'));
      }
      return call(api.POST('/api/music/{id}/label', { params: { path: { id: task.track } } }));
    },
    onSettled: () => client.invalidateQueries({ queryKey: keys.music }),
  });
}

export function usePatchTrack() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: ({ id, change }: { id: string; change: MusicTrackChange }) =>
      call(api.PATCH('/api/music/{id}', { params: { path: { id } }, body: change })),
    onSuccess: () => client.invalidateQueries({ queryKey: keys.music }),
  });
}

// Songs (and proof files) go into music/inbox/ as they are: the body is the file.
export function useUploadMusic() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: async (files: File[]) => {
      const names: string[] = [];
      for (const file of files) {
        const response = await fetchRaw(`/api/music/upload?name=${encodeURIComponent(file.name)}`, {
          method: 'POST',
          headers: { 'Content-Type': 'application/octet-stream' },
          body: file,
        });
        names.push(((await response.json()) as { name: string }).name);
      }
      return names;
    },
    onSettled: () => client.invalidateQueries({ queryKey: keys.music }),
  });
}

export function useUploadProof() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: async ({ id, file }: { id: string; file: File }) => {
      const response = await fetchRaw(`/api/music/${encodeURIComponent(id)}/proof?name=${encodeURIComponent(file.name)}`, {
        method: 'PUT',
        headers: { 'Content-Type': 'application/octet-stream' },
        body: file,
      });
      return (await response.json()) as unknown;
    },
    onSettled: () => client.invalidateQueries({ queryKey: keys.music }),
  });
}

export function useSampleInfo() {
  return useQuery({ queryKey: keys.sample, queryFn: () => call(api.GET('/api/sample-project')) });
}

export function useBrowse(path: string, enabled: boolean) {
  return useQuery({
    queryKey: keys.browse(path),
    queryFn: () => call(api.GET('/api/fs/browse', { params: { query: path ? { path } : {} } })),
    enabled,
  });
}

export interface NewProject {
  id: string;
  name?: string;
  inputs: string[];
  theme: Theme;
  casual: boolean;
}

export function useCreateProject() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (body: NewProject) => call(api.POST('/api/projects', { body })),
    onSuccess: () => client.invalidateQueries({ queryKey: keys.projects }),
  });
}

export function useCreateSample() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (useSamples: boolean) =>
      call(api.POST('/api/sample-project', { body: { use_samples: useSamples } })) as Promise<Project>,
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: keys.projects });
      void client.invalidateQueries({ queryKey: keys.sample });
    },
  });
}

export function useDeleteProject() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (id: string) => call(api.DELETE('/api/projects/{id}', { params: { path: { id } } })),
    onSuccess: () => client.invalidateQueries({ queryKey: keys.projects }),
  });
}

export function useRestoreProject() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (entry: string) => call(api.POST('/api/trash/{entry}/restore', { params: { path: { entry } } })),
    onSuccess: () => client.invalidateQueries({ queryKey: keys.projects }),
  });
}

export type StageName =
  | 'ingest'
  | 'transcribe'
  | 'analyze'
  | 'plan'
  | 'music'
  | 'render'
  | 'thumbnail'
  | 'metadata'
  | 'check'
  | 'semua';

export function useRunStage(project: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (args: { stage: StageName; rerun?: boolean; preview?: boolean }) =>
      call(
        api.POST('/api/projects/{id}/stages/{stage}/run', {
          params: { path: { id: project, stage: args.stage } },
          body: { rerun: args.rerun ?? false, preview: args.preview ?? false },
        }),
      ) as Promise<Job>,
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: keys.project(project) });
      void client.invalidateQueries({ queryKey: keys.projects });
    },
  });
}

export function useCancelJob() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (job: string) => call(api.POST('/api/jobs/{job}/cancel', { params: { path: { job } } })),
    onSuccess: (job) => {
      void client.invalidateQueries({ queryKey: keys.project(job.project) });
      void client.invalidateQueries({ queryKey: keys.projects });
    },
  });
}

export interface SettingsPatch {
  config?: Partial<Record<keyof Config, unknown>>;
  style?: Record<string, unknown>;
}

export function useSaveSettings() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (patch: SettingsPatch) =>
      call(api.PUT('/api/settings', { body: patch as { config?: Record<string, never> } })),
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: keys.settings });
      void client.invalidateQueries({ queryKey: keys.doctor });
      // The brand page shows which fonts style.yaml uses.
      void client.invalidateQueries({ queryKey: keys.brand });
    },
  });
}

export function useChangeStatus(project: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (change: ProjectStatus | { status: ProjectStatus; upload_date?: string }) =>
      call(
        api.PATCH('/api/projects/{id}/status', {
          params: { path: { id: project } },
          body: typeof change === 'string' ? { status: change } : change,
        }),
      ),
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: keys.project(project) });
      void client.invalidateQueries({ queryKey: keys.projects });
      void client.invalidateQueries({ queryKey: calendarKeys.all });
    },
  });
}

// ---- Saran pengambilan footage (Fase 8)

export function useShotTemplates() {
  return useQuery({ queryKey: keys.shotTemplates, queryFn: () => call(api.GET('/api/shot-templates')), staleTime: 60_000 });
}

// `enabled`: only once the project says a brief exists (avoids an expected 404).
export function useBrief(id: string, enabled = true) {
  return useQuery({
    enabled,
    queryKey: keys.brief(id),
    queryFn: () => optional(call(api.GET('/api/projects/{id}/brief', { params: { path: { id } } }))),
  });
}

export function useSaveBrief(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (brief: Omit<Brief, 'schema_version' | 'trip_type'> & { trip_type?: Brief['trip_type'] }) =>
      call(api.POST('/api/projects/{id}/brief', { params: { path: { id } }, body: brief as Brief })),
    onSuccess: (brief) => {
      client.setQueryData(keys.brief(id), brief);
      void client.invalidateQueries({ queryKey: keys.shotlist(id) });
      void client.invalidateQueries({ queryKey: keys.project(id) });
    },
  });
}

// `enabled`: only once the project says a list exists (avoids an expected 404).
export function useShotList(id: string, enabled = true) {
  return useQuery({
    enabled,
    queryKey: keys.shotlist(id),
    queryFn: () => optional(call(api.GET('/api/projects/{id}/shotlist', { params: { path: { id } } }))),
  });
}

export function useGenerateShotList(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (noAi: boolean) =>
      call(api.POST('/api/projects/{id}/shotlist/generate', { params: { path: { id } }, body: { no_ai: noAi } })) as Promise<Job>,
    onSuccess: () => void client.invalidateQueries({ queryKey: keys.project(id) }),
  });
}

export function useSaveShotList(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (list: ShotList) => call(api.PUT('/api/projects/{id}/shotlist', { params: { path: { id } }, body: list })),
    onSuccess: () => void client.invalidateQueries({ queryKey: keys.shotlist(id) }),
  });
}

export function useGapReport(id: string, enabled = true) {
  return useQuery({
    enabled,
    queryKey: keys.gapReport(id),
    queryFn: () => optional(call(api.GET('/api/projects/{id}/gap-report', { params: { path: { id } } }))),
  });
}

export function useRunGapReport(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (noAi: boolean) =>
      call(api.POST('/api/projects/{id}/gap-report', { params: { path: { id } }, body: { no_ai: noAi } })) as Promise<Job>,
    onSuccess: () => void client.invalidateQueries({ queryKey: keys.project(id) }),
  });
}

// ---- Format & tema (Fase 9)

const formatKeys = {
  formats: ['formats'] as const,
  format: (id: string) => ['formats', id] as const,
  outputs: (id: string) => ['project', id, 'outputs'] as const,
  costs: (id: string) => ['project', id, 'costs'] as const,
  kids: (id: string) => ['project', id, 'kids-rating'] as const,
  locations: ['locations'] as const,
  sun: (lat: number, lon: number, date: string, tz: number) => ['sun', lat, lon, date, tz] as const,
};

export function useFormats() {
  return useQuery({ queryKey: formatKeys.formats, queryFn: () => call(api.GET('/api/formats')) });
}

export function useFormat(id: string | null) {
  return useQuery({
    enabled: !!id,
    queryKey: formatKeys.format(id ?? ''),
    queryFn: () => call(api.GET('/api/formats/{format}', { params: { path: { format: id ?? '' } } })),
  });
}

export function useSaveFormat() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (format: VideoFormat) =>
      call(api.PUT('/api/formats/{format}', { params: { path: { format: format.id } }, body: format })),
    onSuccess: (doc, format) => {
      client.setQueryData(formatKeys.format(format.id), doc);
      void client.invalidateQueries({ queryKey: formatKeys.formats });
    },
  });
}

export function useResetFormat() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (id: string) => call(api.DELETE('/api/formats/{format}', { params: { path: { format: id } } })),
    onSuccess: (_, id) => {
      void client.invalidateQueries({ queryKey: formatKeys.format(id) });
      void client.invalidateQueries({ queryKey: formatKeys.formats });
    },
  });
}

export function useChangeFormats(project: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (body: { format?: string; extra_formats?: string[] }) =>
      call(api.PATCH('/api/projects/{id}/formats', { params: { path: { id: project } }, body })),
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: keys.project(project) });
      void client.invalidateQueries({ queryKey: formatKeys.outputs(project) });
      void client.invalidateQueries({ queryKey: keys.projects });
    },
  });
}

export function useOutputs(id: string) {
  return useQuery({
    queryKey: formatKeys.outputs(id),
    queryFn: () => call(api.GET('/api/projects/{id}/outputs', { params: { path: { id } } })),
  });
}

export function useCosts(id: string) {
  return useQuery({
    queryKey: formatKeys.costs(id),
    queryFn: () => call(api.GET('/api/projects/{id}/costs', { params: { path: { id } } })),
  });
}

export function useSaveCosts(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (costs: Omit<Costs, 'schema_version'>) =>
      call(api.PUT('/api/projects/{id}/costs', { params: { path: { id } }, body: costs as never })),
    onSuccess: () => void client.invalidateQueries({ queryKey: formatKeys.costs(id) }),
  });
}

export function useKidsRating(id: string) {
  return useQuery({
    queryKey: formatKeys.kids(id),
    queryFn: () => call(api.GET('/api/projects/{id}/kids-rating', { params: { path: { id } } })),
  });
}

export function useSaveKidsRating(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (rating: Omit<KidsRating, 'schema_version'>) =>
      call(api.PUT('/api/projects/{id}/kids-rating', { params: { path: { id } }, body: rating as never })),
    onSuccess: (saved) => client.setQueryData(formatKeys.kids(id), saved),
  });
}

export function useLocations() {
  return useQuery({ queryKey: formatKeys.locations, queryFn: () => call(api.GET('/api/locations')) });
}

export function useSaveLocations() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (library: Omit<LocationLibrary, 'schema_version'>) =>
      call(api.PUT('/api/locations', { body: library as never })),
    onSuccess: (saved) => client.setQueryData(formatKeys.locations, saved),
  });
}

// Sun times are computed on the server without internet; `null` coordinates skip the call.
export function useSun(lat: number | undefined, lon: number | undefined, date: string, tz = 7) {
  const ready = lat !== undefined && lon !== undefined && /^\d{4}-\d{2}-\d{2}$/.test(date);
  return useQuery({
    enabled: ready,
    queryKey: formatKeys.sun(lat ?? 0, lon ?? 0, date, tz),
    queryFn: () => call(api.GET('/api/sun', { params: { query: { lat: lat ?? 0, lon: lon ?? 0, date, tz } } })),
    staleTime: Infinity,
  });
}

// ---- Kalender konten (Fase 10)

// The family's date, not the server's: the browser sends it with every calendar request.
export function todayLocal(now: Date = new Date()): string {
  const pad = (n: number) => String(n).padStart(2, '0');
  return `${now.getFullYear()}-${pad(now.getMonth() + 1)}-${pad(now.getDate())}`;
}

export const calendarKeys = {
  all: ['calendar'] as const,
  month: (month: string) => ['calendar', month] as const,
  worklog: (id: string) => ['project', id, 'worklog'] as const,
  reviews: ['calendar', 'reviews'] as const,
};

export function useCalendar(month = '') {
  return useQuery({
    queryKey: calendarKeys.month(month),
    queryFn: () => call(api.GET('/api/calendar', { params: { query: { month: month || undefined, today: todayLocal() } } })),
    // Moving to another month keeps the page (and the month shown so far) instead of a loader.
    placeholderData: (previous) => previous,
  });
}

export function usePatchProject(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (changes: {
      name?: string;
      trip_start?: string | null;
      trip_end?: string | null;
      upload_date?: string | null;
      trip_type?: 'syuting_penuh' | 'santai';
    }) => call(api.PATCH('/api/projects/{id}', { params: { path: { id } }, body: changes })),
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: keys.projects });
      void client.invalidateQueries({ queryKey: keys.project(id) });
      void client.invalidateQueries({ queryKey: calendarKeys.all });
    },
  });
}

export function useWorklog(id: string) {
  return useQuery({
    queryKey: calendarKeys.worklog(id),
    queryFn: () => call(api.GET('/api/projects/{id}/worklog', { params: { path: { id } } })),
  });
}

export function useAddWork(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (entry: { step: string; minutes: number; date?: string; note?: string }) =>
      call(
        api.POST('/api/projects/{id}/worklog', {
          params: { path: { id }, query: { today: todayLocal() } },
          body: { ...entry, source: 'manual' },
        }),
      ),
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: calendarKeys.worklog(id) });
      void client.invalidateQueries({ queryKey: calendarKeys.all });
    },
  });
}

export function useReviews() {
  return useQuery({
    queryKey: calendarKeys.reviews,
    queryFn: () => call(api.GET('/api/reviews', { params: { query: { today: todayLocal() } } })),
  });
}

export function useSaveReview() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (answers: { still_fun: 'ya' | 'lumayan' | 'tidak'; keep: string; change: string; notes: string }) =>
      call(api.POST('/api/reviews', { params: { query: { today: todayLocal() } }, body: answers })),
    onSuccess: () => void client.invalidateQueries({ queryKey: calendarKeys.all }),
  });
}

// Status change of any project (the board moves cards between columns).
export function useMoveProject() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: ({ project, status, upload_date }: { project: string; status: ProjectStatus; upload_date?: string }) =>
      call(api.PATCH('/api/projects/{id}/status', { params: { path: { id: project } }, body: { status, upload_date } })),
    onSuccess: (_data, { project }) => {
      void client.invalidateQueries({ queryKey: keys.projects });
      void client.invalidateQueries({ queryKey: keys.project(project) });
      void client.invalidateQueries({ queryKey: calendarKeys.all });
    },
  });
}

// ---------------------------------------------------------------- paste mode (Claude tasks)

export function useManualTasks(project: string) {
  return useQuery({
    queryKey: keys.manual(project),
    queryFn: () => call(api.GET('/api/projects/{id}/manual', { params: { path: { id: project } } })),
  });
}

export async function fetchManualPrompt(project: string, task: string): Promise<string> {
  const response = await fetchRaw(`/api/projects/${encodeURIComponent(project)}/manual/${encodeURIComponent(task)}/prompt`);
  return response.text();
}

function useManualAction(action: 'answer' | 'skip' | 'reopen') {
  const client = useQueryClient();
  return useMutation({
    mutationFn: ({ project, task, text }: { project: string; task: string; text?: string }) => {
      const params = { params: { path: { id: project, task } } };
      if (action === 'answer') {
        return call(api.POST('/api/projects/{id}/manual/{task}/answer', { ...params, body: text ?? '', bodySerializer: (b) => b }));
      }
      if (action === 'skip') {
        return call(api.POST('/api/projects/{id}/manual/{task}/skip', params));
      }
      return call(api.POST('/api/projects/{id}/manual/{task}/reopen', params));
    },
    onSuccess: (_r, { project }) => {
      void client.invalidateQueries({ queryKey: keys.project(project) });
      void client.invalidateQueries({ queryKey: ['jobs'] });
    },
  });
}

export const useManualAnswer = () => useManualAction('answer');
export const useManualSkip = () => useManualAction('skip');
export const useManualReopen = () => useManualAction('reopen');

// ---- Fase 13: narration, colour matching between cameras, brand folder

export function useNarration(id: string) {
  return useQuery({
    queryKey: keys.narration(id),
    queryFn: () => call(api.GET('/api/projects/{id}/narration', { params: { path: { id } } })),
  });
}

// A recording (MediaRecorder blob or a chosen file) goes up as the raw body.
export function useUploadNarration(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: async ({ blob, ext, slot, label, filter }: { blob: Blob; ext: string; slot: NarrationSlot; label: string; filter: NoiseFilter }) => {
      const query = new URLSearchParams({ ext, slot, label, filter });
      const response = await fetchRaw(`/api/projects/${encodeURIComponent(id)}/narration?${query.toString()}`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/octet-stream' },
        body: blob,
      });
      return (await response.json()) as NarrationTake;
    },
    onSettled: () => client.invalidateQueries({ queryKey: keys.narration(id) }),
  });
}

export function useReprocessNarration(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: ({ take, filter }: { take: string; filter: NoiseFilter }) =>
      call(api.POST('/api/projects/{id}/narration/{take}/reprocess', { params: { path: { id, take } }, body: { filter } })),
    onSettled: () => client.invalidateQueries({ queryKey: keys.narration(id) }),
  });
}

export function useDeleteNarration(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (take: string) => call(api.DELETE('/api/projects/{id}/narration/{take}', { params: { path: { id, take } } })),
    onSettled: () => client.invalidateQueries({ queryKey: keys.narration(id) }),
  });
}

export function usePlaceNarration(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: ({ take, section_id, position }: { take: string; section_id?: string; position?: number }) =>
      call(
        api.PUT('/api/projects/{id}/narration/{take}/place', {
          params: { path: { id, take } },
          body: { ...(section_id ? { section_id } : {}), ...(position !== undefined ? { position } : {}) },
        }),
      ),
    onSettled: () => client.invalidateQueries({ queryKey: keys.narration(id) }),
  });
}

export function useUnplaceNarration(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (take: string) => call(api.DELETE('/api/projects/{id}/narration/{take}/place', { params: { path: { id, take } } })),
    onSettled: () => client.invalidateQueries({ queryKey: keys.narration(id) }),
  });
}

export function useColorMatch(id: string) {
  return useQuery({
    queryKey: keys.color(id),
    queryFn: () => call(api.GET('/api/projects/{id}/color', { params: { path: { id } } })),
  });
}

export function usePatchColor(id: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (body: { enabled?: boolean; reference_device?: string; remeasure?: boolean }) =>
      call(api.PATCH('/api/projects/{id}/color', { params: { path: { id } }, body })),
    onSuccess: (data) => client.setQueryData(keys.color(id), data),
  });
}

export function useColorPreview(id: string) {
  return useMutation({
    mutationFn: () => call(api.POST('/api/projects/{id}/color/preview', { params: { path: { id } } })),
  });
}

export function useBrand() {
  return useQuery({ queryKey: keys.brand, queryFn: () => call(api.GET('/api/brand')) });
}

export function useUploadBrand() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: async ({ kind, file, query }: { kind: BrandKind; file: Blob; query?: Record<string, string> }) => {
      const params = new URLSearchParams(query ?? {});
      const response = await fetchRaw(`/api/brand/${kind}${params.size ? '?' + params.toString() : ''}`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/octet-stream' },
        body: file,
      });
      return (await response.json()) as BrandInfo;
    },
    onSuccess: (data) => client.setQueryData(keys.brand, data),
    onSettled: () => client.invalidateQueries({ queryKey: keys.settings }),
  });
}

export function useDeleteBrand() {
  const client = useQueryClient();
  return useMutation({
    mutationFn: ({ kind, name }: { kind: BrandKind; name?: string }) =>
      call(api.DELETE('/api/brand/{kind}', { params: { path: { kind }, query: name ? { name } : {} } })),
    onSuccess: (data) => client.setQueryData(keys.brand, data),
  });
}
