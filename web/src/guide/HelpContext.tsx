import { createContext, useContext } from 'react';
import type { HelpTopic } from './guides';

export interface HelpValue {
  open: (topic: HelpTopic) => void;
  close: () => void;
  topic: HelpTopic | null;
}

export const HelpContext = createContext<HelpValue>({ open: () => {}, close: () => {}, topic: null });

export const useHelp = () => useContext(HelpContext);
