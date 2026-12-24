import type { components } from './schema';

type Schemas = components['schemas'];

export type Project = Schemas['Project'];
export type ProjectSummary = Schemas['ProjectSummary'];
export type ProjectDetail = Schemas['ProjectDetail'];
export type StageState = Schemas['StageState'];
export type Job = Schemas['Job'];
export type JobStatus = Job['status'];
export type JobEvent = Schemas['JobEvent'];
export type ClipList = Schemas['ClipList'];
export type Clip = ClipList['clips'][number];
export type SceneList = Schemas['SceneList'];
export type Scene = SceneList['scenes'][number];
export type Transcript = Schemas['Transcript'];
export type TranscriptClip = Transcript['clips'][number];
export type TranscriptSegment = TranscriptClip['segments'][number];
export type ServerInfo = Schemas['ServerInfo'];
export type DoctorReport = Schemas['DoctorReport'];
export type DoctorCheck = DoctorReport['checks'][number];
export type Settings = Schemas['Settings'];
export type Config = Schemas['Config'];
export type Browse = Schemas['Browse'];
export type SampleInfo = Schemas['SampleInfo'];
export type MusicLibrary = Schemas['MusicLibrary'];
export type ProjectStatus = Project['status'];
export type Theme = Project['theme'];
