import { useState } from 'react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import { createBrowserRouter, createMemoryRouter, RouterProvider, type RouteObject } from 'react-router';
import { ApiError } from './api/client';
import { Layout } from './components/Layout';
import type { JobEventsOptions } from './hooks/useJobEvents';
import { PreferencesContext, usePreferencesState } from './hooks/usePreferences';
import { BrandPage } from './pages/Brand';
import { CalendarPage } from './pages/Calendar';
import { Clips } from './pages/Clips';
import { Dashboard } from './pages/Dashboard';
import { Evaluation } from './pages/Evaluation';
import { Glossary, NotFound } from './pages/Glossary';
import { Locations } from './pages/Locations';
import { NarrationColorPage } from './pages/NarrationColor';
import { MusicPage } from './pages/Music';
import { Pipeline } from './pages/Pipeline';
import { ReviewPage } from './pages/Review';
import { LocationLayout, OnLocation } from './pages/OnLocation';
import { Settings } from './pages/Settings';
import { ShotPlan } from './pages/ShotPlan';
import { CostsPage, KidsRatingPage } from './pages/TripData';

export function routes(events?: JobEventsOptions): RouteObject[] {
  return [
    {
      element: <Layout events={events} />,
      children: [
        { index: true, element: <Dashboard /> },
        { path: 'proyek/:id', element: <Pipeline /> },
        { path: 'proyek/:id/klip', element: <Clips /> },
        { path: 'proyek/:id/rencana', element: <ShotPlan /> },
        { path: 'proyek/:id/evaluasi', element: <Evaluation /> },
        { path: 'proyek/:id/biaya', element: <CostsPage /> },
        { path: 'proyek/:id/nilai-anak', element: <KidsRatingPage /> },
        { path: 'proyek/:id/narasi', element: <NarrationColorPage /> },
        { path: 'lokasi-wisata', element: <Locations /> },
        { path: 'kalender', element: <CalendarPage /> },
        { path: 'musik', element: <MusicPage /> },
        { path: 'brand', element: <BrandPage /> },
        { path: 'evaluasi-3-bulanan', element: <ReviewPage /> },
        { path: 'pengaturan', element: <Settings /> },
        { path: 'glosarium', element: <Glossary /> },
        { path: '*', element: <NotFound /> },
      ],
    },
    { element: <LocationLayout />, children: [{ path: 'lokasi/:id', element: <OnLocation /> }] },
  ];
}

export function makeQueryClient() {
  return new QueryClient({
    defaultOptions: {
      queries: {
        staleTime: 5_000,
        refetchOnWindowFocus: true,
        // Retrying 4xx answers does not help: the message already says what to do.
        retry: (count, error) => !(error instanceof ApiError && error.status >= 400 && error.status < 500) && count < 2,
      },
    },
  });
}

export function App({
  client: givenClient,
  initialPath,
  events,
}: {
  client?: QueryClient;
  initialPath?: string;
  events?: JobEventsOptions;
}) {
  const prefs = usePreferencesState();
  // Made once: a new router or query client would throw away the page state.
  const [client] = useState(() => givenClient ?? makeQueryClient());
  const [router] = useState(() =>
    initialPath ? createMemoryRouter(routes(events), { initialEntries: [initialPath] }) : createBrowserRouter(routes(events)),
  );
  return (
    <PreferencesContext.Provider value={prefs}>
      <QueryClientProvider client={client}>
        <RouterProvider router={router} />
      </QueryClientProvider>
    </PreferencesContext.Provider>
  );
}
