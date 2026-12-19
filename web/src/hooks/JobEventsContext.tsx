import { createContext, useContext } from 'react';
import type { JobEvent } from '../api/types';
import type { ConnectionState } from './useJobEvents';

export interface JobEventsValue {
  state: ConnectionState;
  latest: Record<string, JobEvent>;
}

export const JobEventsContext = createContext<JobEventsValue>({ state: 'menghubungkan', latest: {} });

export const useLiveEvents = () => useContext(JobEventsContext);
