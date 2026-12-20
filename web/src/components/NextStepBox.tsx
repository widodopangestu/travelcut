import { Link } from 'react-router';
import { useRunStage } from '../api/queries';
import type { Job, Project, StageState } from '../api/types';
import { useLiveEvents } from '../hooks/JobEventsContext';
import { nextStep } from '../nextStep';
import { ErrorMessage } from './ui';

export function NextStepBox({
  project,
  stages,
  active,
  showPipelineLink,
  shots,
  waiting,
}: {
  project: Project;
  stages?: StageState[];
  active?: Job;
  showPipelineLink?: boolean;
  shots?: { has_shotlist: boolean };
  waiting?: number;
}) {
  const live = useLiveEvents().latest[project.id];
  const current =
    active && live && live.job_id === active.id
      ? { ...active, current_stage: live.stage ?? active.current_stage, percent: live.percent ?? active.percent }
      : active;
  const step = nextStep(project, stages, current, shots, waiting);
  const run = useRunStage(project.id);
  return (
    <section aria-label="Langkah berikutnya" className="rounded-lg border border-accent/40 bg-accent-soft p-3">
      <p className="text-xs font-semibold tracking-wide text-accent uppercase">Langkah berikutnya</p>
      <p className="mt-1 text-sm">{step.text}</p>
      <div className="mt-2 flex flex-wrap gap-2">
        {step.run && (
          <button
            type="button"
            className="btn btn-primary"
            disabled={run.isPending}
            onClick={() => step.run && run.mutate({ stage: step.run.stage })}
          >
            {step.run.label}
          </button>
        )}
        {step.runOnly && (
          <button
            type="button"
            className="btn"
            disabled={run.isPending}
            onClick={() => step.runOnly && run.mutate({ stage: step.runOnly.stage })}
          >
            {step.runOnly.label}
          </button>
        )}
        {step.link && (
          <Link to={step.link.to} className="btn">
            {step.link.label}
          </Link>
        )}
        {showPipelineLink && (
          <Link to={`/proyek/${project.id}`} className="btn">
            Buka pipeline
          </Link>
        )}
      </div>
      {run.error && (
        <div className="mt-2">
          <ErrorMessage error={run.error} />
        </div>
      )}
    </section>
  );
}
