import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { api, call } from './client';
import type { Brief, Config, Job, Project, ProjectStatus, ShotList, Theme } from './types';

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

export function useMusic() {
  return useQuery({ queryKey: keys.music, queryFn: () => call(api.GET('/api/music')) });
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
    },
  });
}

export function useChangeStatus(project: string) {
  const client = useQueryClient();
  return useMutation({
    mutationFn: (status: ProjectStatus) =>
      call(api.PATCH('/api/projects/{id}/status', { params: { path: { id: project } }, body: { status } })),
    onSuccess: () => {
      void client.invalidateQueries({ queryKey: keys.project(project) });
      void client.invalidateQueries({ queryKey: keys.projects });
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
