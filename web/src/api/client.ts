import createClient from 'openapi-fetch';
import type { paths } from './schema';

// The server answers errors as {"error": {"code", "message", "detail"}} with an Indonesian
// message that already says what to do. ApiError keeps that message for the UI.
export class ApiError extends Error {
  readonly status: number;
  readonly code: string;
  readonly detail?: string;

  constructor(status: number, code: string, message: string, detail?: string) {
    super(message);
    this.name = 'ApiError';
    this.status = status;
    this.code = code;
    this.detail = detail;
  }
}

interface ErrorBody {
  error?: { code?: string; message?: string; detail?: string };
}

const fallbackMessage: Record<number, string> = {
  401: 'Butuh token. Buka tautan bertoken yang tercetak saat travelcut-server --lan dijalankan, atau pindai QR-nya.',
  403: 'Permintaan ditolak. Buka TravelCut langsung dari alamatnya sendiri.',
  404: 'Data tidak ditemukan.',
  502: 'Server tidak bisa menghubungi layanan lain (misalnya Ollama). Jalankan Cek sistem di Pengaturan.',
};

export function toApiError(status: number, body: unknown): ApiError {
  const error = (body as ErrorBody | undefined)?.error;
  const message =
    error?.message ?? fallbackMessage[status] ?? `Server menjawab dengan kode ${status}. Coba lagi, atau lihat log server.`;
  return new ApiError(status, error?.code ?? 'http_' + status, message, error?.detail);
}

export const networkError = () =>
  new ApiError(
    0,
    'network',
    'Tidak bisa menghubungi travelcut-server. Pastikan server masih berjalan, lalu muat ulang halaman.',
  );

export const api = createClient<paths>({
  baseUrl: typeof window === 'undefined' ? 'http://localhost' : window.location.origin,
  credentials: 'same-origin',
  // Looked up on every call (not captured once), so tests can replace fetch.
  fetch: (request: Request) => globalThis.fetch(request),
});

// Unwraps an openapi-fetch result: data, or an ApiError with the server's message.
export async function call<T>(
  request: Promise<{ data?: T; error?: unknown; response: Response }>,
): Promise<T> {
  let result: { data?: T; error?: unknown; response: Response };
  try {
    result = await request;
  } catch {
    throw networkError();
  }
  if (!result.response.ok || result.error !== undefined) {
    throw toApiError(result.response.status, result.error);
  }
  return result.data as T;
}

// Endpoints that do not answer JSON (manual prompt text, diagnosis zip) or that are not
// covered by openapi-fetch's typing; same error handling.
export async function fetchRaw(path: string, init?: RequestInit): Promise<Response> {
  let response: Response;
  try {
    response = await fetch(path, { credentials: 'same-origin', ...init });
  } catch {
    throw networkError();
  }
  if (!response.ok) {
    let body: unknown;
    try {
      body = await response.json();
    } catch {
      body = undefined;
    }
    throw toApiError(response.status, body);
  }
  return response;
}

export const mediaUrl = (project: string, relative: string) =>
  `/media/${encodeURIComponent(project)}/${relative.split('/').map(encodeURIComponent).join('/')}`;
