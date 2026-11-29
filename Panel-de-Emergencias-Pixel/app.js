'use strict';

/**
 * Panel web del Sistema de Gestión de Emergencias (SGE).
 *
 * ESTRUCTURAS DE DATOS USADAS EN ESTE ARCHIVO
 * =============================================
 *
 * 1. HISTORIAL → AUDITORÍA EN POSTGRESQL
 *    El antiguo historial en `localStorage` se reemplazó por un registro de auditoría
 *    append-only que vive en PostgreSQL y se consulta en `#/auditoria`. El panel solo
 *    lee `/api/auditoria`; no guarda eventos localmente ni puede modificarlos.
 *    - Cada fila trae actor, tipo, entidad, payload JSON completo y el hash encadenado
 *      que calcula la base de datos.
 *
 * 2. COLAS CON PRIORIDAD (listas de la API) — COLAS OPERATIVAS POR DEPARTAMENTO
 *    Las colas de cada departamento NO viven en el navegador: el navegador las consume ya
 *    ordenadas por el motor C++ (`/api/colas`), donde cada departamento usa una
 *    `std::priority_queue<Usuario>` (heap binario) con la severidad como prioridad.
 *    - Por qué: el orden de atención lo decide la gravedad, no el orden de llegada, y el
 *      backend lo garantiza con un heap en vez de reordenar la lista en el cliente.
 *    - Cómo: `normalizeQueuePayload` conserva el orden que entrega el servidor y
 *      `filterQueueItems` solo filtra por severidad/departamento/texto sin alterar la
 *      prioridad.
 *
 * 3. COLA FIFO — COLA DE PROCESAMIENTO DE ENTRADA
 *    La cola de entrada del motor C++ (`std::queue<SolicitudEntrante>` en
 *    `ProcesadorEmergencias`) procesa los reportes en el orden en que se recibieron.
 *
 * 4. ÁRBOL BINARIO DE BÚSQUEDA — ENCUESTAS DE SATISFACCIÓN (`#/encuestas`)
 *    El ABB vive en el motor C++ y se consulta por `/api/encuestas`; el panel dibuja el
 *    histograma, los extremos (mínimo/máximo) y permite insertar/eliminar/regenerar.
 *
 * 5. GRAFO VIAL + DIJKSTRA — MAPA REAL DE BOGOTÁ (`#/mapa`)
 *    Leaflet dibuja las localidades y la red vial real. El motor C++ calcula la ruta de
 *    la unidad con Dijkstra y el panel solo pinta la polilínea que devuelve la API.
 *
 * Ver `docs/ESTRUCTURAS_DATOS.md` y `docs/AUDITORIA.md` para el detalle.
 */

const CONFIG_KEY = 'sge.config.v2';
const DRAFT_KEY = 'sge.borrador.v1';
const MAX_TEXT = 4000;
const MIN_TEXT = 3;
const MAX_RECORD_SECONDS = 120;
const FALLBACK_BACKEND = 'http://127.0.0.1:8100';

function defaultApiBase() {
  try {
    if (window.location.protocol === 'file:') return FALLBACK_BACKEND;
    const host = window.location.hostname;
    const port = window.location.port;
    if ((host === 'localhost' || host === '127.0.0.1') && port !== '8100') {
      return FALLBACK_BACKEND;
    }
  } catch {}
  return '';
}

const DEFAULT_ENDPOINTS = {
  salud: '/salud',
  clasificar: '/clasificar',
  audio: '/procesar-audio',
  transcribir: '/transcribir',
  calentar: '/calentar',
  emergencias: '/api/emergencias',
  colas: '/api/colas',
  unidades: '/api/unidades',
  mapa: '/api/mapa',
  auditoria: '/api/auditoria',
  auditoriaResumen: '/api/auditoria/resumen',
  auditoriaCsv: '/api/auditoria/export.csv',
  simulacionEstado: '/api/simulacion/estado',
  simulacionPaso: '/api/simulacion/paso',
  simulacionIniciar: '/api/simulacion/iniciar',
  simulacionDetener: '/api/simulacion/detener',
  automatizacionEstado: '/api/automatizacion/estado',
  automatizacionIniciar: '/api/automatizacion/iniciar',
  automatizacionDetener: '/api/automatizacion/detener',
  automatizacionPaso: '/api/automatizacion/paso',
  flotaRegenerar: '/api/flota/regenerar',
  inicializar: '/api/operaciones/inicializar',
  encuestas: '/api/encuestas',
  encuestasRango: '/api/encuestas/rango',
  encuestasRegenerar: '/api/encuestas/regenerar'
};

const DEFAULT_CONFIG = {
  apiBase: '',
  provider: 'laya',
  refreshSec: 12,
  audioMaxMb: 15,
  endpoints: { ...DEFAULT_ENDPOINTS }
};

const DEPARTMENTS = {
  bomberos: { label: 'Bomberos', short: 'BOM', icon: 'fire' },
  policia: { label: 'Policía', short: 'POL', icon: 'police' },
  ambulancia: { label: 'Ambulancia', short: 'AMB', icon: 'ambulance' },
  defensa_civil: { label: 'Defensa Civil', short: 'DC', icon: 'shield' }
};

const DEPARTMENT_ALIASES = {
  bomberos: 'bomberos',
  bombero: 'bomberos',
  bomber: 'bomberos',
  fire: 'bomberos',
  incendio: 'bomberos',
  incendios: 'bomberos',
  rescate: 'bomberos',
  policia: 'policia',
  policial: 'policia',
  police: 'policia',
  seguridad: 'policia',
  transito: 'policia',
  ambulancia: 'ambulancia',
  ambulancias: 'ambulancia',
  ems: 'ambulancia',
  medico: 'ambulancia',
  medica: 'ambulancia',
  salud: 'ambulancia',
  defensa_civil: 'defensa_civil',
  defensacivil: 'defensa_civil',
  proteccion_civil: 'defensa_civil',
  proteccioncivil: 'defensa_civil',
  civil: 'defensa_civil',
  rescate_civil: 'defensa_civil',
  sin_asignar: 'sin_asignar'
};

const SEVERITIES = {
  1: { label: 'Crítica', short: 'CRÍTICA' },
  2: { label: 'Alta', short: 'ALTA' },
  3: { label: 'Media', short: 'MEDIA' },
  4: { label: 'Baja', short: 'BAJA' },
  5: { label: 'Informativa', short: 'INFORMATIVA' }
};

const NAV_ITEMS = [
  { name: 'estado', hash: '#/estado', label: 'Estado', icon: 'pulse' },
  { name: 'ingreso', hash: '#/ingreso', label: 'Ingreso', icon: 'plus' },
  { name: 'colas', hash: '#/colas', label: 'Colas', icon: 'queues' },
  { name: 'mapa', hash: '#/mapa', label: 'Mapa', icon: 'map' },
  { name: 'encuestas', hash: '#/encuestas', label: 'Encuestas', icon: 'survey' },
  { name: 'auditoria', hash: '#/auditoria', label: 'Auditoría', icon: 'history' }
];

const ICONS = {
  pulse: '<path d="M1 8h3l1-4 3 9 2-6 1 1h4" fill="none" stroke="currentColor" stroke-width="2"/>',
  plus: '<path d="M7 2h2v5h5v2H9v5H7V9H2V7h5z" fill="currentColor"/>',
  queues: '<path d="M2 3h12v2H2zM2 7h12v2H2zM2 11h8v2H2z" fill="currentColor"/>',
  map: '<path d="M2 2h5v5H2zM9 2h5v5H9zM2 9h5v5H2zM9 9h5v5H9z" fill="none" stroke="currentColor" stroke-width="2"/>',
  history: '<path d="M8 2a6 6 0 1 0 5.2 9M8 4v4l3 2" fill="none" stroke="currentColor" stroke-width="2"/><path d="M1 3h4v4H1z" fill="currentColor"/>',
  gear: '<path d="M6 1h4v2h2v2h2v4h-2v2h-2v2H6v-2H4v-2H2V5h2V3h2z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M6 6h4v4H6z" fill="currentColor"/>',
  refresh: '<path d="M13 3v4H9M3 13V9h4" fill="none" stroke="currentColor" stroke-width="2"/><path d="M13 7a6 6 0 0 0-10-2M3 9a6 6 0 0 0 10 2" fill="none" stroke="currentColor" stroke-width="2"/>',
  fire: '<path d="M8 1l2 4 2 1 1 3v3l-2 2H5l-2-2V9l1-3 2-1 1-3z" fill="currentColor"/><path d="M8 8l1 2v2H7V9z" fill="#050505"/>',
  police: '<path d="M8 1l5 2v5l-5 6-5-6V3z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M7 5h2v2h2v2H9v2H7V9H5V7h2z" fill="currentColor"/>',
  ambulance: '<path d="M2 4h7v8H2zM9 7h3l2 2v3H9z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M5 5h2v2h2v2H7v2H5V9H3V7h2z" fill="currentColor"/><path d="M3 13h3v2H3zM11 13h3v2h-3z" fill="currentColor"/>',
  shield: '<path d="M8 1l5 2v5l-5 6-5-6V3z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M7 4h2v5H7zM5 6h6v2H5z" fill="currentColor"/>',
  upload: '<path d="M7 2h2v7h3L8 13 4 9h3z" fill="currentColor"/><path d="M2 14h12v2H2z" fill="currentColor"/>',
  mic: '<path d="M6 2h4v7H6zM4 7h2v3h4V7h2v3l-2 2v2H7v2H5v-2H4l-2-2z" fill="currentColor"/>',
  file: '<path d="M3 1h7l3 3v11H3z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M10 1v4h3M5 8h6v2H5zM5 11h4v2H5z" fill="currentColor"/>',
  check: '<path d="M2 8l4 4 8-9-2-2-6 7-2-2z" fill="currentColor"/>',
  x: '<path d="M3 2l5 5 5-5 2 2-5 5 5 5-2 2-5-5-5 5-2-2 5-5-5-5z" fill="currentColor"/>',
  alert: '<path d="M8 1l7 13H1z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M7 5h2v5H7zM7 11h2v2H7z" fill="currentColor"/>',
  info: '<path d="M8 1a7 7 0 1 0 0 14A7 7 0 0 0 8 1z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M7 7h2v5H7zM7 3h2v2H7z" fill="currentColor"/>',
  copy: '<path d="M5 4h9v10H5z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M2 1h9v2H4v8H2z" fill="currentColor"/>',
  trash: '<path d="M5 2h6v2H5zM3 4h10v2H3zM4 6h8v9H4z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M6 8h1v5H6zM9 8h1v5H9z" fill="currentColor"/>',
  send: '<path d="M1 2l14 6-14 6 3-6z" fill="currentColor"/><path d="M4 8h8v2H4z" fill="#050505"/>',
  left: '<path d="M7 2v3h3v2H7v3H5V7H2V5h3z" fill="currentColor"/><path d="M2 4h2v2H2zM2 8h2v2H2z" fill="currentColor"/>',
  right: '<path d="M9 2v3h3v2H9v3H7V7H4V5h3z" fill="currentColor"/><path d="M12 4h2v2h-2zM12 8h2v2h-2z" fill="currentColor"/>',
  stop: '<path d="M3 3h10v10H3z" fill="currentColor"/>',
  play: '<path d="M4 2l9 6-9 6z" fill="currentColor"/>',
  wifi: '<path d="M1 6h14v2H1z" fill="currentColor"/><path d="M3 9h10v2H3z" fill="currentColor"/><path d="M5 12h6v2H5z" fill="currentColor"/>',
  clock: '<path d="M8 1a7 7 0 1 0 0 14A7 7 0 0 0 8 1z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M7 4h2v5h4v2H7z" fill="currentColor"/>',
  location: '<path d="M8 1l4 4v4l-4 6-4-6V5z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M6 5h4v4H6z" fill="currentColor"/>',
  spark: '<path d="M7 1h2v4h4v2H9v4H7V7H3V5h4z" fill="currentColor"/><path d="M12 11h2v2h2v2h-4z" fill="currentColor"/>',
  text: '<path d="M2 3h12v2H2zM2 7h12v2H2zM2 11h8v2H2z" fill="currentColor"/>',
  audio: '<path d="M2 6h3l4-3v10L5 10H2zM11 5h2v2h1v2h-1v2h-2zM14 3h2v2h-2z" fill="currentColor"/>',
  external: '<path d="M9 1h6v6h-2V5l-5 5-2-2 5-5H9z" fill="currentColor"/><path d="M2 8h2v6h6v2H2z" fill="currentColor"/>',
  wave: '<path d="M1 7h2v2H1zM4 4h2v8H4zM7 2h2v12H7zM10 4h2v8h-2zM13 7h2v2h-2z" fill="currentColor"/>',
  survey: '<path d="M2 1h12v14H2z" fill="none" stroke="currentColor" stroke-width="2"/><path d="M4 10h2v3H4zM7 7h2v6H7zM10 4h2v9h-2z" fill="currentColor"/>'
};

const DATE_TIME = new Intl.DateTimeFormat('es-ES', {
  day: '2-digit',
  month: 'short',
  hour: '2-digit',
  minute: '2-digit'
});

const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => Array.from(root.querySelectorAll(selector));

class AppError extends Error {
  constructor(message, options = {}) {
    super(message);
    this.name = 'AppError';
    this.type = options.type || 'api';
    this.status = options.status || 0;
    this.detail = options.detail || '';
  }
}

const state = {
  config: loadConfig(),
  draft: loadDraft(),
  health: {
    status: 'idle',
    data: null,
    error: null,
    checkedAt: null,
    loading: false,
    failureType: null
  },
  queues: {
    status: 'idle',
    data: [],
    error: null,
    updatedAt: null,
    loading: false,
    source: null,
    errorNotified: false
  },
  units: {
    status: 'idle',
    data: [],
    error: null,
    updatedAt: null,
    loading: false,
    source: null,
    errorNotified: false
  },
  intake: {
    mode: 'texto',
    text: '',
    media: null,
    lat: null,
    lng: null,
    zone: null,
    submitting: false,
    error: null,
    recording: false,
    recordStarting: false,
    recordSeconds: 0
  },
  enqueue: { loading: false, error: null },
  warmup: { loading: false },
  filters: {
    queueDept: 'todas',
    queueSeverity: 'todas',
    queueQuery: '',
    mapSeverity: 'todas',
    mapDept: 'todas'
  },
  mapData: {
    status: 'idle',
    data: null,
    error: null,
    updatedAt: null,
    loading: false
  },
  audit: {
    status: 'idle',
    data: [],
    total: 0,
    summary: null,
    error: null,
    updatedAt: null,
    loading: false,
    filters: { tipo: '', entidad: '', entidadId: '', q: '' },
    limit: 50,
    offset: 0
  },
  surveys: {
    status: 'idle',
    data: null,
    error: null,
    loading: false,
    range: null,
    updatedAt: null
  },
  simulation: {
    status: 'idle',
    data: null,
    error: null,
    loading: false,
    interval: 15
  },
  automation: {
    status: 'idle',
    data: null,
    error: null,
    loading: false
  },
  lastAttended: null,
  attending: null,
  attendedOverrides: {}
};

const viewRoot = document.getElementById('view');
let routeToken = 0;
let activeRoute = { name: 'inicio', id: null };
let pollTimer = null;
let activeRefresh = null;
let recorderSession = null;
let activeDialog = null;

// --- Leaflet ---------------------------------------------------------------
const BOGOTA_CENTER = [4.6483, -74.0833];
const BOGOTA_ZOOM = 11;
const DEPT_COLORS = {
  bomberos: '#ff6b77',
  policia: '#7ab8ff',
  ambulancia: '#9be38b',
  defensa_civil: '#e8c15b',
  sin_asignar: '#9aa4b2'
};
let tacticalMap = null;
let tacticalLayers = null;
let tacticalUnitMarkers = new Map();
let tacticalUnitRoutes = new Map();
let intakeMap = null;
let intakeMarker = null;
let localitiesGeoJson = null;
let localitiesPromise = null;

function isObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function escapeHtml(value) {
  return String(value ?? '').replace(/[&<>"']/g, (character) => {
    if (character === '&') return '&amp;';
    if (character === '<') return '&lt;';
    if (character === '>') return '&gt;';
    if (character === '"') return '&quot;';
    return '&#39;';
  });
}

function truncate(value, limit) {
  const text = String(value ?? '');
  return text.length > limit ? `${text.slice(0, Math.max(0, limit - 1))}…` : text;
}

function uid(prefix = 'ID') {
  const random = Math.random().toString(36).slice(2, 8);
  return `${prefix}-${Date.now().toString(36)}-${random}`.toUpperCase();
}

function delay(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function clamp(value, min, max) {
  return Math.min(max, Math.max(min, value));
}

function normalizeKey(value) {
  return String(value ?? '')
    .normalize('NFD')
    .replace(/[\u0300-\u036f]/g, '')
    .toLowerCase()
    .trim()
    .replace(/[\s\-]+/g, '_')
    .replace(/[^a-z0-9_]/g, '');
}

function stringValue(value) {
  if (typeof value === 'string') return value.trim();
  if (typeof value === 'number' && Number.isFinite(value)) return String(value);
  if (Array.isArray(value)) {
    for (const item of value) {
      const text = stringValue(item);
      if (text) return text;
    }
  }
  if (isObject(value)) {
    return stringValue(value.nombre ?? value.name ?? value.label ?? value.valor ?? value.value ?? value.descripcion);
  }
  return '';
}

function firstNumber() {
  for (const argument of arguments) {
    const value = typeof argument === 'string' ? argument.replace(',', '.').trim() : argument;
    const number = Number(value);
    if (value !== '' && value !== null && value !== undefined && Number.isFinite(number)) return number;
  }
  return null;
}

function formatDate(value) {
  const date = value instanceof Date ? value : new Date(value);
  if (Number.isNaN(date.getTime())) return '—';
  return DATE_TIME.format(date);
}

function timeAgo(value) {
  const date = value instanceof Date ? value : new Date(value);
  if (Number.isNaN(date.getTime())) return 'Sin fecha';
  const difference = Date.now() - date.getTime();
  const future = difference < 0;
  const seconds = Math.abs(difference) / 1000;
  let text = '';
  if (seconds < 60) text = 'ahora';
  else if (seconds < 3600) text = `${Math.floor(seconds / 60)} min`;
  else if (seconds < 86400) text = `${Math.floor(seconds / 3600)} h`;
  else if (seconds < 604800) text = `${Math.floor(seconds / 86400)} d`;
  else return formatDate(date);
  if (text === 'ahora') return future ? 'en un momento' : 'ahora';
  return future ? `en ${text}` : `hace ${text}`;
}

function formatBytes(bytes) {
  const value = Number(bytes);
  if (!Number.isFinite(value) || value <= 0) return '0 KB';
  if (value < 1024 * 1024) return `${Math.max(1, Math.round(value / 1024))} KB`;
  return `${(value / (1024 * 1024)).toFixed(1)} MB`;
}

function formatDuration(totalSeconds) {
  const seconds = Math.max(0, Math.floor(Number(totalSeconds) || 0));
  return `${String(Math.floor(seconds / 60)).padStart(2, '0')}:${String(seconds % 60).padStart(2, '0')}`;
}

function formatLatency(value) {
  const number = Number(value);
  if (!Number.isFinite(number) || number < 0) return '—';
  if (number < 1000) return `${Math.round(number)} ms`;
  return `${(number / 1000).toFixed(1)} s`;
}

function icon(name, className = 'px-icon') {
  const body = ICONS[name] || ICONS.info;
  return `<svg viewBox="0 0 16 16" class="${className}" shape-rendering="crispEdges" aria-hidden="true" focusable="false">${body}</svg>`;
}

function normalizeConfig(raw) {
  const source = isObject(raw) ? raw : {};
  const config = {
    ...DEFAULT_CONFIG,
    ...source,
    endpoints: {
      ...DEFAULT_ENDPOINTS,
      ...(isObject(source.endpoints) ? source.endpoints : {})
    }
  };
  config.apiBase = typeof config.apiBase === 'string' ? config.apiBase.trim().replace(/\/+$/, '') : '';
  if (!config.apiBase || /^https?:\/\/(localhost|127\.0\.0\.1):8000$/i.test(config.apiBase)) {
    config.apiBase = defaultApiBase();
  }
  config.provider = typeof config.provider === 'string' && config.provider.trim() ? config.provider.trim() : 'laya';
  config.refreshSec = [10, 12, 15].includes(Number(config.refreshSec)) ? Number(config.refreshSec) : 12;
  config.audioMaxMb = [10, 15, 25, 30].includes(Number(config.audioMaxMb)) ? Number(config.audioMaxMb) : 15;
  for (const key of Object.keys(DEFAULT_ENDPOINTS)) {
    config.endpoints[key] = typeof config.endpoints[key] === 'string' && config.endpoints[key].trim()
      ? config.endpoints[key].trim()
      : DEFAULT_ENDPOINTS[key];
  }
  return config;
}

function loadConfig() {
  try {
    const raw = localStorage.getItem(CONFIG_KEY);
    return normalizeConfig(raw ? JSON.parse(raw) : null);
  } catch {
    return normalizeConfig(null);
  }
}

function persistConfig() {
  try {
    localStorage.setItem(CONFIG_KEY, JSON.stringify(state.config));
  } catch {
    toast('warn', 'Configuración no guardada', 'El navegador bloqueó el almacenamiento local.');
  }
}

function loadDraft() {
  try {
    const raw = sessionStorage.getItem(DRAFT_KEY);
    if (!raw) return null;
    const parsed = JSON.parse(raw);
    if (!isObject(parsed)) return null;
    return {
      ...parsed,
      localId: parsed.localId || uid('HIS'),
      departamentos: Array.isArray(parsed.departamentos) ? parsed.departamentos.map(normalizeDepartmentToken).filter(Boolean) : []
    };
  } catch {
    return null;
  }
}

function persistDraft() {
  try {
    if (state.draft) sessionStorage.setItem(DRAFT_KEY, JSON.stringify(state.draft));
    else sessionStorage.removeItem(DRAFT_KEY);
  } catch {
    return;
  }
}

function normalizeDepartmentToken(value) {
  let key = normalizeKey(value);
  if (!key) return null;
  if (DEPARTMENT_ALIASES[key]) return DEPARTMENT_ALIASES[key];
  if (key.startsWith('bomber')) return 'bomberos';
  if (key.startsWith('polic')) return 'policia';
  if (key.startsWith('ambulan') || key.startsWith('medical') || key.startsWith('medic')) return 'ambulancia';
  if (key.includes('defensa') || key.includes('proteccion_civil')) return 'defensa_civil';
  return key;
}

function normalizeDepartments(value) {
  const result = [];
  const add = (item) => {
    if (item === null || item === undefined) return;
    if (Array.isArray(item)) {
      item.forEach(add);
      return;
    }
    if (isObject(item)) {
      if (Array.isArray(item.departamentos)) add(item.departamentos);
      else if (item.nombre || item.name || item.label || item.id) add(item.nombre ?? item.name ?? item.label ?? item.id);
      else {
        for (const [key, enabled] of Object.entries(item)) {
          if (enabled === true) add(key);
        }
      }
      return;
    }
    const raw = String(item).trim();
    if (!raw) return;
    const wholeKey = normalizeDepartmentToken(raw);
    if (wholeKey && DEPARTMENT_ALIASES[normalizeKey(raw)]) {
      if (!result.includes(wholeKey)) result.push(wholeKey);
      return;
    }
    const parts = raw.split(/\s*[,/;+|]\s*|\s+y\s+/i).filter(Boolean);
    for (const part of parts.length ? parts : [raw]) {
      const key = normalizeDepartmentToken(part);
      if (key && !result.includes(key)) result.push(key);
    }
  };
  add(value);
  return result;
}

function departmentLabel(key) {
  if (DEPARTMENTS[key]) return DEPARTMENTS[key].label;
  if (key === 'sin_asignar') return 'Sin asignar';
  return String(key || 'Sin asignar').replace(/_/g, ' ').replace(/\b\w/g, (letter) => letter.toUpperCase());
}

function departmentShort(key) {
  if (DEPARTMENTS[key]) return DEPARTMENTS[key].short;
  if (key === 'sin_asignar') return 'S/A';
  return departmentLabel(key).slice(0, 4).toUpperCase();
}

function departmentIcon(key) {
  return DEPARTMENTS[key]?.icon || 'alert';
}

function deptChip(key) {
  return `<span class="dept-chip" data-dept="${escapeHtml(key)}">${icon(departmentIcon(key))}${escapeHtml(departmentLabel(key))}</span>`;
}

function normalizeSeverity(value) {
  if (value === null || value === undefined || value === '') return null;
  const number = Number(String(value).replace(',', '.').trim());
  if (Number.isFinite(number)) {
    const rounded = Math.round(number);
    return rounded >= 1 && rounded <= 5 ? rounded : null;
  }
  const key = normalizeKey(value);
  if (['critico', 'critica', 'critical', 'rojo', 'roja', 'inmediato', 'inmediata'].includes(key)) return 1;
  if (['alto', 'alta', 'high', 'naranja', 'urgente'].includes(key)) return 2;
  if (['medio', 'media', 'medium', 'amarillo', 'moderado'].includes(key)) return 3;
  if (['bajo', 'baja', 'low', 'azul', 'leve'].includes(key)) return 4;
  if (['info', 'informativo', 'informativa', 'verde', 'minimo'].includes(key)) return 5;
  return null;
}

function normalizeConfidence(value) {
  if (value === null || value === undefined || value === '') return null;
  let number = Number(String(value).replace('%', '').replace(',', '.').trim());
  if (!Number.isFinite(number)) return null;
  if (number > 1) number /= 100;
  return clamp(number, 0, 1);
}

function normalizeCoordinate(value) {
  if (value === null || value === undefined || value === '') return null;
  const number = Number(value);
  if (!Number.isFinite(number)) return null;
  return Math.round(clamp(number, 0, 1000));
}

function pickValue(objects, keys) {
  for (const object of objects) {
    if (!isObject(object)) continue;
    for (const key of keys) {
      const value = object[key];
      if (value !== undefined && value !== null && value !== '') return value;
    }
  }
  return undefined;
}

function candidateObjects(value) {
  const objects = [];
  const seen = new Set();
  const walk = (candidate, depth) => {
    if (!isObject(candidate) || seen.has(candidate) || depth > 3) return;
    seen.add(candidate);
    objects.push(candidate);
    for (const key of ['data', 'resultado', 'result', 'clasificacion', 'classification', 'analisis', 'analysis', 'respuesta', 'response', 'reporte', 'emergencia']) {
      if (isObject(candidate[key])) walk(candidate[key], depth + 1);
    }
  };
  walk(value, 0);
  return objects;
}

function normalizeHealth(payload, measuredLatency) {
  const root = isObject(payload) ? (isObject(payload.data) ? payload.data : payload) : {};
  const objects = candidateObjects(payload);
  const rawStatus = normalizeKey(pickValue(objects, ['estado', 'status', 'situacion', 'health', 'state']));
  let status = 'ok';
  if (payload === false || payload?.ok === false || /error|down|fall|unhealthy|critico|offline/.test(rawStatus)) status = 'error';
  else if (/degrad|warn|parcial|limited|revision/.test(rawStatus)) status = 'degraded';
  else if (/ok|healthy|up|ready|operativ|online|disponible/.test(rawStatus)) status = 'ok';
  else if (payload?.ok === true) status = 'ok';
  const checks = isObject(root.checks) ? root.checks : isObject(root.servicios) ? root.servicios : isObject(root.dependencies) ? root.dependencies : {};
  return {
    status,
    provider: stringValue(pickValue(objects, ['proveedor', 'provider', 'llm_provider', 'proveedor_llm'])) || '',
    model: stringValue(pickValue(objects, ['modelo', 'model', 'modelo_llm', 'llm_model'])) || '',
    version: stringValue(pickValue(objects, ['version', 'version_api', 'api_version'])) || '',
    latency: firstNumber(pickValue(objects, ['latencia_ms', 'latency_ms', 'latencia', 'latency']), measuredLatency),
    checks,
    raw: payload
  };
}

function readinessFrom(value) {
  if (value === true) return { value: 'ok', text: 'OPERATIVO' };
  if (value === false) return { value: 'bad', text: 'NO DISPONIBLE' };
  if (isObject(value)) {
    if (typeof value.conectada === 'boolean') {
      return value.conectada ? { value: 'ok', text: 'CONECTADA' } : { value: 'bad', text: 'SIN CONEXIÓN' };
    }
    if (typeof value.activa === 'boolean') {
      return value.activa ? { value: 'ok', text: 'SIMULANDO' } : { value: 'warn', text: 'DETENIDA' };
    }
    const nestedStatus = normalizeKey(value.estado ?? value.status ?? value.health);
    if (value.ok === false || value.available === false || value.ready === false || value.healthy === false) return { value: 'bad', text: 'NO DISPONIBLE' };
    if (value.ok === true || value.available === true || value.ready === true || value.healthy === true) {
      return { value: nestedStatus.includes('degrad') ? 'warn' : 'ok', text: nestedStatus.includes('degrad') ? 'DEGRADADO' : 'OPERATIVO' };
    }
    if (/error|down|fall|unhealthy/.test(nestedStatus)) return { value: 'bad', text: 'NO DISPONIBLE' };
    if (/degrad|warn|parcial/.test(nestedStatus)) return { value: 'warn', text: 'DEGRADADO' };
    if (/ok|healthy|up|ready|operativ|online/.test(nestedStatus)) return { value: 'ok', text: 'OPERATIVO' };
  }
  if (typeof value === 'string') {
    const key = normalizeKey(value);
    if (/error|down|fall|unhealthy|offline/.test(key)) return { value: 'bad', text: 'NO DISPONIBLE' };
    if (/degrad|warn|parcial|limited/.test(key)) return { value: 'warn', text: 'DEGRADADO' };
    if (/ok|healthy|up|ready|operativ|online|disponible/.test(key)) return { value: 'ok', text: 'OPERATIVO' };
  }
  return { value: 'unknown', text: 'SIN DATO' };
}

function findCheck(keys) {
  const checks = state.health.data?.checks;
  const raw = isObject(state.health.data?.raw) ? state.health.data.raw : {};
  const sources = [checks, raw].filter(isObject);
  for (const source of sources) {
    const normalized = Object.entries(source).map(([key, value]) => [normalizeKey(key), value]);
    for (const key of keys) {
      const direct = source[key];
      if (direct !== undefined) return direct;
      const found = normalized.find(([name]) => name === normalizeKey(key));
      if (found) return found[1];
    }
  }
  return undefined;
}

function endpointFor(key) {
  const path = state.config.endpoints[key] || DEFAULT_ENDPOINTS[key] || '';
  if (!path) throw new AppError(`No hay una ruta configurada para ${key}.`, { type: 'config' });
  if (/^https?:\/\//i.test(path)) return path;
  const rawBase = String(state.config.apiBase || '').trim().replace(/\/+$/, '');
  const base = rawBase || defaultApiBase();
  if (!base) return path.startsWith('/') ? path : `/${path}`;
  return `${base}${path.startsWith('/') ? '' : '/'}${path}`;
}

function appendQuery(url, key, value) {
  return `${url}${url.includes('?') ? '&' : '?'}${encodeURIComponent(key)}=${encodeURIComponent(value)}`;
}

function extractErrorDetail(body) {
  if (typeof body === 'string') return body.trim().slice(0, 350);
  if (!isObject(body)) return '';
  const detail = body.detail ?? body.message ?? body.error ?? body.mensaje ?? body.detalle;
  if (typeof detail === 'string') return detail.trim().slice(0, 350);
  if (Array.isArray(detail)) {
    return detail.slice(0, 3).map((item) => {
      if (typeof item === 'string') return item;
      if (isObject(item)) return item.msg || item.message || item.detail || '';
      return '';
    }).filter(Boolean).join(' · ').slice(0, 350);
  }
  if (isObject(detail)) return extractErrorDetail(detail);
  if (Array.isArray(body.errors)) return body.errors.map((item) => stringValue(item)).filter(Boolean).join(' · ').slice(0, 350);
  return '';
}

async function apiRequest(url, options = {}) {
  const method = options.method || 'GET';
  const timeout = options.timeout || 30000;
  const sourceBody = options.body ?? null;
  const controller = new AbortController();
  let timedOut = false;
  const timer = setTimeout(() => {
    timedOut = true;
    controller.abort();
  }, timeout);
  const headers = { Accept: 'application/json', ...(options.headers || {}) };
  let body = sourceBody;
  if (sourceBody !== null && typeof sourceBody === 'object' && !(sourceBody instanceof FormData) && !(sourceBody instanceof Blob)) {
    headers['Content-Type'] = 'application/json';
    body = JSON.stringify(sourceBody);
  }
  let response;
  try {
    response = await fetch(url, {
      method,
      headers,
      body: body ?? undefined,
      signal: controller.signal,
      mode: 'cors',
      cache: 'no-store'
    });
  } catch (error) {
    if (timedOut) throw new AppError('La solicitud superó el tiempo de espera. El backend no respondió a tiempo.', { type: 'timeout' });
    if (error?.name === 'AbortError') throw new AppError('La solicitud fue cancelada.', { type: 'abort' });
    throw new AppError('No se pudo conectar con el backend. Revisa la URL base, que el servicio esté activo y que CORS permita este origen.', {
      type: 'network',
      detail: error?.message || ''
    });
  } finally {
    clearTimeout(timer);
  }
  const text = await response.text().catch(() => '');
  let data = null;
  if (text) {
    try {
      data = JSON.parse(text);
    } catch {
      data = text;
    }
  }
  if (!response.ok) {
    const detail = extractErrorDetail(data) || response.statusText || 'Sin detalle';
    throw new AppError(`El backend respondió HTTP ${response.status}. ${detail}`.trim(), {
      type: 'http',
      status: response.status,
      detail
    });
  }
  return data;
}

function readableError(error) {
  if (error instanceof AppError) {
    if (error.type === 'network') {
      return navigator.onLine
        ? 'No se pudo alcanzar el backend. Verifica la URL base y la configuración CORS.'
        : 'El navegador está sin conexión. Reconecta y vuelve a intentarlo.';
    }
    if (error.type === 'timeout') return 'La operación tardó demasiado. El backend no respondió a tiempo.';
    if (error.type === 'validation') return error.message;
    if (error.type === 'invalid') return error.message;
    if (error.type === 'config') return error.message;
    return error.message;
  }
  return error?.message || 'Ocurrió un error inesperado.';
}

function renderNav(activeName) {
  const topLinks = NAV_ITEMS.map((item) => {
    const current = item.name === activeName ? ' aria-current="page"' : '';
    return `<a class="nav-link" href="${item.hash}" data-nav="${item.name}"${current}>${icon(item.icon)}<span>${escapeHtml(item.label)}</span></a>`;
  }).join('');
  const bottomLinks = NAV_ITEMS.map((item) => {
    const current = item.name === activeName ? ' aria-current="page"' : '';
    return `<a class="bottom-link" href="${item.hash}" data-nav="${item.name}"${current}>${icon(item.icon)}<span>${escapeHtml(item.label)}</span></a>`;
  }).join('');
  const topNav = document.getElementById('top-nav');
  const bottomNav = document.getElementById('bottom-nav');
  if (topNav) topNav.innerHTML = topLinks;
  if (bottomNav) bottomNav.innerHTML = bottomLinks;
  $$('.top-actions [data-nav]').forEach((element) => {
    if (element.dataset.nav === activeName) element.setAttribute('aria-current', 'page');
    else element.removeAttribute('aria-current');
  });
}

function navForRoute(route) {
  if (route.name === 'detalle') return 'colas';
  if (route.name === 'resultado') return 'ingreso';
  if (['estado', 'ingreso', 'colas', 'mapa', 'encuestas', 'auditoria', 'config'].includes(route.name)) return route.name;
  return '';
}

function updateChrome() {
  const offlineBanner = document.getElementById('offline-banner');
  const offlineText = document.getElementById('offline-text');
  const netPill = document.getElementById('net-pill');
  const netText = document.getElementById('net-text');
  const offline = !navigator.onLine || state.health.failureType === 'network';
  if (offlineBanner) offlineBanner.hidden = !offline;
  if (offlineText) {
    offlineText.textContent = !navigator.onLine
      ? 'El navegador no tiene conexión. Los datos en pantalla pueden estar desactualizados.'
      : 'No se pudo alcanzar el backend configurado. Revisa la URL y vuelve a intentarlo.';
  }
  let netKind = 'unknown';
  let netLabel = 'SIN SEÑAL';
  let netTitle = 'Estado de conexión con el backend';
  if (!navigator.onLine) {
    netKind = 'error';
    netLabel = 'OFFLINE';
    netTitle = 'El navegador está sin conexión';
  } else if (state.health.loading) {
    netKind = 'unknown';
    netLabel = 'VERIFICANDO';
    netTitle = 'Comprobando el backend';
  } else if (state.health.status === 'ok') {
    netKind = 'ok';
    netLabel = 'EN LÍNEA';
    netTitle = 'Backend accesible';
  } else if (state.health.status === 'degraded') {
    netKind = 'degraded';
    netLabel = 'DEGRADADO';
    netTitle = 'El backend responde con limitaciones';
  } else if (state.health.status === 'error') {
    netKind = 'error';
    netLabel = 'ERROR';
    netTitle = state.health.error || 'No se pudo verificar el backend';
  }
  if (netPill) {
    netPill.className = `net-pill is-${netKind}`;
    netPill.title = netTitle;
  }
  if (netText) netText.textContent = netLabel;
}

async function refreshHealth(options = {}) {
  if (state.health.loading) return false;
  const manual = Boolean(options.manual);
  const previousStatus = state.health.status;
  const previousError = state.health.error;
  state.health.loading = true;
  state.health.error = null;
  updateChrome();
  if (activeRoute.name === 'estado') repaint(renderStatusView(), false);
  const started = performance.now();
  try {
    const payload = await apiRequest(endpointFor('salud'), { timeout: 15000 });
    const measured = Math.round(performance.now() - started);
    const normalized = normalizeHealth(payload, measured);
    state.health = {
      status: normalized.status,
      data: normalized,
      error: null,
      checkedAt: Date.now(),
      loading: false,
      failureType: null
    };
    updateChrome();
    if (activeRoute.name === 'estado') repaint(renderStatusView(), false);
    if ((previousStatus === 'error' || previousError) && normalized.status !== 'error') {
      toast('success', 'Conexión restablecida', 'El backend vuelve a responder.');
    }
    if (manual) {
      const copy = normalized.status === 'ok'
        ? 'El backend respondió correctamente.'
        : normalized.status === 'degraded'
          ? 'El backend respondió, pero reporta un estado degradado.'
          : 'El backend respondió con un estado de error.';
      toast(normalized.status === 'ok' ? 'success' : 'warn', 'Comprobación completada', copy);
    }
    return normalized.status === 'ok' || normalized.status === 'degraded';
  } catch (error) {
    state.health = {
      status: 'error',
      data: null,
      error: readableError(error),
      checkedAt: Date.now(),
      loading: false,
      failureType: error instanceof AppError && (error.type === 'network' || error.type === 'timeout') ? 'network' : 'http'
    };
    updateChrome();
    if (activeRoute.name === 'estado') repaint(renderStatusView(), false);
    if (manual) toast('error', 'Sin respuesta del backend', state.health.error);
    return false;
  }
}

function renderReadinessRow(label, detail, readiness) {
  return `<div class="readiness-row">
    <div class="readiness-label"><strong>${escapeHtml(label)}</strong><span>${escapeHtml(detail)}</span></div>
    <span class="readiness-value ${readiness.value === 'ok' ? 'ok' : readiness.value === 'bad' ? 'bad' : readiness.value === 'warn' ? 'warn' : ''}">${escapeHtml(readiness.text)}</span>
  </div>`;
}

function renderStatusView() {
  const health = state.health;
  const showingFresh = health.loading && !health.checkedAt;
  let statusKey = health.status;
  let statusWord = 'SIN DATO';
  let statusClass = 'is-loading';
  if (!navigator.onLine) {
    statusKey = 'error';
  }
  if (showingFresh) {
    statusWord = 'VERIFICANDO';
    statusClass = 'is-loading';
  } else if (statusKey === 'ok') {
    statusWord = 'EN LÍNEA';
    statusClass = 'is-ok';
  } else if (statusKey === 'degraded') {
    statusWord = 'DEGRADADO';
    statusClass = 'is-degraded';
  } else if (statusKey === 'error') {
    statusWord = navigator.onLine ? 'SIN ENLACE' : 'SIN CONEXIÓN';
    statusClass = 'is-error';
  }
  const provider = health.data?.provider || state.config.provider || '—';
  const model = health.data?.model || 'No informado';
  const latency = health.data?.latency;
  const classificationCheck = readinessFrom(findCheck(['clasificador', 'clasificacion', 'classifier', 'clasify']));
  const audioCheck = readinessFrom(findCheck(['audio', 'procesar_audio', 'transcripcion', 'transcriber', 'stt']));
  const queueCheck = readinessFrom(findCheck(['colas', 'emergencias', 'queues']));
  let backendReadiness = { value: 'unknown', text: 'SIN DATO' };
  if (showingFresh || health.status === 'idle') backendReadiness = { value: 'warn', text: 'VERIFICANDO' };
  else if (statusKey === 'ok') backendReadiness = { value: 'ok', text: 'OPERATIVO' };
  else if (statusKey === 'degraded') backendReadiness = { value: 'warn', text: 'DEGRADADO' };
  else if (statusKey === 'error') backendReadiness = { value: 'bad', text: 'SIN ENLACE' };
  const providerReadiness = state.health.status === 'ok'
    ? { value: 'ok', text: provider.toUpperCase() }
    : state.health.status === 'degraded'
      ? { value: 'warn', text: provider.toUpperCase() }
      : { value: 'unknown', text: provider.toUpperCase() };
  const queuesReadiness = queueCheck.value === 'unknown'
    ? { value: 'unknown', text: 'API REAL' }
    : queueCheck;
  const detail = health.error
    ? `<div class="status-detail is-danger"><strong>Detalle del último fallo</strong><p>${escapeHtml(health.error)}</p></div>`
    : health.status === 'degraded'
      ? '<div class="status-detail is-warn"><strong>Servicio degradado</strong><p>El backend responde, pero alguna capacidad puede no estar disponible. Revisa el calentamiento del proveedor antes de clasificar.</p></div>'
      : '';
  return `<section aria-labelledby="status-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Centro de mando · Diagnóstico</span>
        <h1 id="status-title" class="page-title">ESTADO DEL <span class="accent">SISTEMA</span></h1>
        <p class="lead">Comprueba el enlace con el clasificador, el proveedor LLM y las capacidades operativas antes de iniciar el turno.</p>
      </div>
      <div class="page-head-actions">
        <button type="button" class="btn btn-secondary" data-action="refresh-health" ${health.loading ? 'disabled' : ''}>${icon('refresh')}Actualizar</button>
        <a class="btn btn-primary" href="#/ingreso">${icon('plus')}Nuevo reporte</a>
      </div>
    </div>
    <div class="status-grid">
      <section class="panel status-primary" aria-live="polite">
        <div class="status-topline">
          <div>
            <span class="eyebrow">Enlace operativo</span>
            <div class="status-word ${statusClass}">${statusWord}</div>
          </div>
          <span class="badge ${statusKey === 'ok' ? 'badge-success' : statusKey === 'degraded' ? 'badge-warn' : statusKey === 'error' ? 'badge-danger' : 'badge-gold'}">${escapeHtml(statusKey.toUpperCase())}</span>
        </div>
        <div class="status-provider">
          <span class="label-mono muted">PROVEEDOR LLM</span>
          <strong>${escapeHtml(provider)}</strong>
          <span class="badge badge-muted">${escapeHtml(model)}</span>
        </div>
        <dl class="status-meta">
          <div class="status-meta-cell"><dt>Última comprobación</dt><dd>${health.checkedAt ? escapeHtml(formatDate(health.checkedAt)) : '—'}</dd></div>
          <div class="status-meta-cell"><dt>Latencia /salud</dt><dd>${escapeHtml(formatLatency(latency))}</dd></div>
          <div class="status-meta-cell"><dt>Modo de colas</dt><dd>API REAL</dd></div>
        </dl>
        ${detail}
        <div class="status-actions">
          <button type="button" class="btn btn-primary" data-action="warmup" ${state.warmup.loading ? 'disabled' : ''}>${icon('spark')}${state.warmup.loading ? 'Calentando…' : 'Precalentar proveedor'}</button>
          <button type="button" class="btn btn-secondary" data-action="refresh-health" ${health.loading ? 'disabled' : ''}>${icon('refresh')}${health.loading ? 'Verificando…' : 'Reintentar'}</button>
          <a class="btn btn-ghost" href="#/config">${icon('gear')}Configurar API</a>
        </div>
      </section>
      <aside class="panel" aria-labelledby="readiness-title">
        <div class="panel-head">
          <div>
            <h2 id="readiness-title" class="panel-title">${icon('pulse')}Capacidades</h2>
            <span class="panel-kicker">Lectura del backend</span>
          </div>
          <span class="live-tag ${health.status === 'ok' ? 'is-live' : health.status === 'error' ? 'is-error' : 'is-warn'}">${health.loading ? 'SINCRONIZANDO' : 'ESTADO'}</span>
        </div>
        <div class="readiness-list">
          ${renderReadinessRow('Backend de clasificación', 'GET /salud · POST /clasificar', backendReadiness)}
          ${renderReadinessRow('Proveedor LLM', `Calentamiento con ${state.config.provider}`, providerReadiness)}
          ${renderReadinessRow('Procesamiento de audio', 'POST /procesar-audio', audioCheck)}
          ${renderReadinessRow('Colas y mapa', '/api/colas · /api/mapa', queuesReadiness)}
          ${renderReadinessRow('Auditoría PostgreSQL', 'auditoria.eventos · triggers', readinessFrom(findCheck(['auditoria', 'auditoria_postgres', 'postgres'])))}
          ${renderReadinessRow('Auto-despacho', '/api/automatizacion/estado', readinessFrom(findCheck(['automatizacion', 'automatization'])))}
          ${renderReadinessRow('Simulación', '/api/simulacion/estado', readinessFrom(findCheck(['simulacion', 'simulation'])))}
        </div>
        <p class="readiness-foot">La comprobación de clasificación se completa al enviar un reporte. Nunca se simula una clasificación real.</p>
      </aside>
    </div>
    <div class="quick-grid">
      <a class="quick-card" href="#/ingreso">${icon('plus')}<strong>Nuevo reporte</strong><span>Texto, archivo de audio o micrófono. Revisa la clasificación antes de encolarla.</span></a>
      <a class="quick-card" href="#/colas">${icon('queues')}<strong>Colas de atención</strong><span>Prioridad por severidad, filtros por departamento y atención independiente.</span></a>
      <a class="quick-card" href="#/mapa">${icon('map')}<strong>Mapa táctico</strong><span>Emergencias y unidades sobre coordenadas X/Y normalizadas de 0 a 1000.</span></a>
    </div>
  </section>`;
}

async function routeStatus(token) {
  showView(renderStatusView(), true);
  const stale = !state.health.checkedAt || Date.now() - state.health.checkedAt > 30000;
  if (state.health.status === 'idle' || stale) {
    await refreshHealth();
    if (token !== routeToken) return;
  }
  startPolling(async () => {
    await refreshHealth();
  }, 30000);
}

function showView(html, fresh) {
  if (!viewRoot) return;
  const current = viewRoot.firstElementChild;
  if (!fresh && current && current.classList.contains('view')) {
    current.innerHTML = html;
  } else {
    viewRoot.innerHTML = `<div class="view">${html}</div>`;
  }
  if (activeRoute.name === 'ingreso') {
    setTimeout(() => initIntakeMap(), 0);
  }
}

function repaint(html, fresh = false) {
  const active = document.activeElement;
  let focusSnapshot = null;
  if (viewRoot && active && viewRoot.contains(active) && ['INPUT', 'TEXTAREA', 'SELECT'].includes(active.tagName)) {
    focusSnapshot = {
      id: active.id,
      field: active.dataset.field || '',
      start: typeof active.selectionStart === 'number' ? active.selectionStart : null,
      end: typeof active.selectionEnd === 'number' ? active.selectionEnd : null
    };
  }
  showView(html, fresh);
  if (!focusSnapshot || !viewRoot) return;
  let target = focusSnapshot.id ? document.getElementById(focusSnapshot.id) : null;
  if (!target && focusSnapshot.field) {
    const field = Array.from(viewRoot.querySelectorAll('[data-field]')).find((element) => element.dataset.field === focusSnapshot.field);
    target = field || null;
  }
  if (target) {
    target.focus({ preventScroll: true });
    if (focusSnapshot.start !== null && typeof target.setSelectionRange === 'function') {
      try {
        target.setSelectionRange(focusSnapshot.start, focusSnapshot.end ?? focusSnapshot.start);
      } catch {
        return;
      }
    }
  }
}

function startPolling(callback, milliseconds) {
  if (pollTimer) clearInterval(pollTimer);
  activeRefresh = callback;
  pollTimer = setInterval(() => {
    if (document.hidden || activeDialog) return;
    Promise.resolve(callback()).catch(() => {});
  }, Math.max(5000, milliseconds));
}

function cleanupView() {
  if (pollTimer) clearInterval(pollTimer);
  pollTimer = null;
  activeRefresh = null;
  if (recorderSession) stopRecording({ discard: true, silent: true });
  if (activeDialog) activeDialog.close(false);
}

function parseRoute() {
  const raw = (location.hash || '#/estado').replace(/^#\/?/, '');
  const path = raw.split('?')[0];
  const parts = path.split('/').filter(Boolean);
  let decoded = [];
  try {
    decoded = parts.map((part) => decodeURIComponent(part));
  } catch {
    decoded = parts;
  }
  const name = (decoded[0] || 'estado').toLowerCase();
  if (name === 'detalle') {
    if (!decoded[1]) return { name: 'desconocida', id: null };
    return { name: 'detalle', id: decoded[1] };
  }
  if (['estado', 'ingreso', 'resultado', 'colas', 'mapa', 'encuestas', 'auditoria', 'config'].includes(name)) {
    return { name, id: null };
  }
  return { name: 'desconocida', id: decoded[0] || null };
}

async function handleRoute() {
  const token = ++routeToken;
  cleanupView();
  const route = parseRoute();
  activeRoute = route;
  renderNav(navForRoute(route));
  updateChrome();
  window.scrollTo(0, 0);
  try {
    if (route.name === 'estado') {
      await routeStatus(token);
      return;
    }
    if (route.name === 'ingreso') {
      if (state.mapData.status === 'idle') await loadMapData();
      if (token !== routeToken) return;
      ensureLocalities();
      showView(renderIngresoView(), true);
      document.title = 'Ingreso // SGE';
      return;
    }
    if (route.name === 'resultado') {
      showView(renderResultadoView(), true);
      document.title = 'Resultado // SGE';
      return;
    }
    if (route.name === 'colas') {
      await routeQueues(token);
      return;
    }
    if (route.name === 'mapa') {
      await routeMap(token);
      return;
    }
    if (route.name === 'detalle') {
      await routeDetail(route.id, token);
      return;
    }
    if (route.name === 'encuestas') {
      await routeSurveys(token);
      return;
    }
    if (route.name === 'auditoria') {
      await routeAudit(token);
      return;
    }
    if (route.name === 'config') {
      document.title = 'Configuración // SGE';
      await loadUnits({ silent: true });
      if (token !== routeToken) return;
      showView(renderConfigView(), true);
      return;
    }
    showView(renderUnknownRoute(route), true);
    document.title = 'Ruta no encontrada // SGE';
  } catch (error) {
    if (token !== routeToken) return;
    showView(renderFatalView('No se pudo abrir la vista', readableError(error)), true);
  }
}

function renderFatalView(title, message) {
  return `<section aria-labelledby="fatal-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Error de interfaz</span>
        <h1 id="fatal-title" class="page-title">${escapeHtml(title)}</h1>
      </div>
    </div>
    <div class="state-panel is-error">
      ${icon('alert')}
      <h2>OPERACIÓN INTERRUMPIDA</h2>
      <p>${escapeHtml(message)}</p>
      <div class="state-actions">
        <button type="button" class="btn btn-primary" data-action="retry-route">${icon('refresh')}Reintentar</button>
        <a class="btn btn-secondary" href="#/estado">${icon('pulse')}Ir al estado</a>
      </div>
    </div>
  </section>`;
}

function renderUnknownRoute(route) {
  return `<section aria-labelledby="unknown-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Navegación</span>
        <h1 id="unknown-title" class="page-title">RUTA NO <span class="accent">ENCONTRADA</span></h1>
        <p class="lead">La dirección solicitada${route.id ? ` (${escapeHtml(route.id)})` : ''} no forma parte del centro de mando.</p>
      </div>
    </div>
    <div class="state-panel">
      ${icon('map')}
      <h2>DESTINO DESCONOCIDO</h2>
      <p>Vuelve al estado del sistema o abre una vista disponible desde la navegación.</p>
      <div class="state-actions"><a class="btn btn-primary" href="#/estado">${icon('pulse')}Volver al estado</a></div>
    </div>
  </section>`;
}

function toast(type, title, message, duration = 5000) {
  const region = document.getElementById('toast-region');
  if (!region) return;
  while (region.children.length >= 3) region.firstElementChild.remove();
  const element = document.createElement('div');
  element.className = `toast is-${type}`;
  const toastIcon = type === 'success' ? 'check' : type === 'error' ? 'alert' : type === 'warn' ? 'alert' : 'info';
  element.innerHTML = `${icon(toastIcon)}<div><strong></strong><span></span></div>`;
  element.querySelector('strong').textContent = title;
  element.querySelector('span').textContent = message || '';
  element.addEventListener('click', () => removeToast(element));
  region.appendChild(element);
  setTimeout(() => removeToast(element), duration);
}

function removeToast(element) {
  if (!element || !element.isConnected) return;
  element.classList.add('is-leaving');
  setTimeout(() => element.remove(), 160);
}

function openDialog(options) {
  if (activeDialog) activeDialog.close(false);
  const root = document.getElementById('modal-root');
  if (!root) return Promise.resolve(false);
  return new Promise((resolve) => {
    const previousFocus = document.activeElement;
    const titleId = uid('DLG');
    const dismissible = options.dismissible !== false;
    const confirmLabel = options.confirmLabel || 'Confirmar';
    const cancelLabel = options.cancelLabel === null ? '' : options.cancelLabel || 'Cancelar';
    root.innerHTML = `<div class="modal-backdrop" data-dialog-backdrop>
      <div class="modal" role="dialog" aria-modal="true" aria-labelledby="${titleId}" tabindex="-1">
        <button type="button" class="icon-btn modal-close" data-dialog-close aria-label="Cerrar diálogo">${icon('x')}</button>
        <h2 class="modal-title" id="${titleId}">${escapeHtml(options.title || 'Confirmar')}</h2>
        <div class="modal-body">${options.body || ''}</div>
        <div class="modal-actions">
          ${cancelLabel ? `<button type="button" class="btn btn-secondary" data-dialog-cancel>${escapeHtml(cancelLabel)}</button>` : ''}
          <button type="button" class="btn ${options.danger ? 'btn-danger' : 'btn-primary'}" data-dialog-confirm>${escapeHtml(confirmLabel)}</button>
        </div>
      </div>
    </div>`;
    const backdrop = root.querySelector('[data-dialog-backdrop]');
    const modal = root.querySelector('.modal');
    const confirmButton = root.querySelector('[data-dialog-confirm]');
    const cancelButton = root.querySelector('[data-dialog-cancel]');
    let settled = false;
    const close = (value) => {
      if (settled) return;
      settled = true;
      document.body.classList.remove('modal-open');
      root.innerHTML = '';
      activeDialog = null;
      if (previousFocus && typeof previousFocus.focus === 'function') {
        try {
          previousFocus.focus({ preventScroll: true });
        } catch {}
      }
      resolve(value);
    };
    const cancel = () => close(false);
    activeDialog = { close, modal };
    document.body.classList.add('modal-open');
    const closeButton = root.querySelector('[data-dialog-close]');
    if (closeButton) closeButton.addEventListener('click', cancel);
    if (cancelButton) cancelButton.addEventListener('click', cancel);
    if (dismissible) {
      backdrop.addEventListener('click', (event) => {
        if (event.target === backdrop) cancel();
      });
    }
    modal.addEventListener('keydown', (event) => {
      if (event.key === 'Escape' && dismissible) {
        event.preventDefault();
        cancel();
        return;
      }
      if (event.key !== 'Tab') return;
      const focusable = $$('a[href], button:not([disabled]), input:not([disabled]), select:not([disabled]), textarea:not([disabled]), [tabindex]:not([tabindex="-1"])', modal).filter((element) => element.offsetParent !== null);
      if (!focusable.length) return;
      const first = focusable[0];
      const last = focusable[focusable.length - 1];
      if (event.shiftKey && document.activeElement === first) {
        event.preventDefault();
        last.focus();
      } else if (!event.shiftKey && document.activeElement === last) {
        event.preventDefault();
        first.focus();
      }
    });
    confirmButton.addEventListener('click', async () => {
      if (confirmButton.disabled) return;
      if (typeof options.onConfirm !== 'function') {
        close(true);
        return;
      }
      confirmButton.disabled = true;
      confirmButton.classList.add('is-loading');
      try {
        const value = await options.onConfirm(modal);
        if (value === false) {
          confirmButton.disabled = false;
          confirmButton.classList.remove('is-loading');
          return;
        }
        close(value === undefined ? true : value);
      } catch (error) {
        confirmButton.disabled = false;
        confirmButton.classList.remove('is-loading');
        toast('error', 'No se pudo confirmar', readableError(error));
      }
    });
    setTimeout(() => {
      const firstFocusable = modal.querySelector('input:not([disabled]), select:not([disabled]), textarea:not([disabled]), button:not([disabled])');
      (firstFocusable || modal).focus({ preventScroll: true });
    }, 0);
  });
}

function confirmDialog(title, body, confirmLabel = 'Confirmar', danger = false) {
  return openDialog({ title, body, confirmLabel, danger });
}

function pointInPolygon(lat, lng, polygon) {
  if (!Array.isArray(polygon) || polygon.length < 3) return false;
  let inside = false;
  for (let i = 0, j = polygon.length - 1; i < polygon.length; j = i++) {
    const [latI, lngI] = polygon[i];
    const [latJ, lngJ] = polygon[j];
    if ((latI > lat) !== (latJ > lat)) {
      const cut = ((lngJ - lngI) * (lat - latI)) / (latJ - latI) + lngI;
      if (lng < cut) inside = !inside;
    }
  }
  return inside;
}

function zoneForPoint(lat, lng) {
  const zones = state.mapData.data?.zonas || [];
  for (const zone of zones) {
    if (pointInPolygon(lat, lng, zone.poligono)) return zone;
  }
  let closest = null;
  let best = Infinity;
  for (const zone of zones) {
    const dLat = (zone.lat ?? 0) - lat;
    const dLng = (zone.lng ?? 0) - lng;
    const distance = dLat * dLat + dLng * dLng;
    if (distance < best) {
      best = distance;
      closest = zone;
    }
  }
  return closest;
}

function currentLocation() {
  const lat = state.intake.lat;
  const lng = state.intake.lng;
  const hasLat = lat !== null && lat !== undefined && lat !== '';
  const hasLng = lng !== null && lng !== undefined && lng !== '';
  if (!hasLat && !hasLng) return { value: null, preview: null, error: null };
  if (!hasLat || !hasLng) {
    return { value: null, preview: null, error: 'Selecciona el punto completo en el mapa o deja la ubicación vacía.' };
  }
  const latitude = Number(lat);
  const longitude = Number(lng);
  if (!Number.isFinite(latitude) || !Number.isFinite(longitude) ||
      latitude < -90 || latitude > 90 || longitude < -180 || longitude > 180) {
    return { value: null, preview: null, error: 'La ubicación seleccionada no es válida.' };
  }
  return { value: { lat: latitude, lng: longitude }, preview: { lat: latitude, lng: longitude }, error: null };
}

function locationPreviewHtml() {
  const point = currentLocation().preview;
  const zone = point ? zoneForPoint(point.lat, point.lng) : null;
  if (point) {
    state.intake.zone = zone ? { id: zone.id, nombre: zone.nombre, departamentos: zone.departamentos } : null;
  }
  const deptos = zone?.departamentos?.length
    ? zone.departamentos.map(departmentLabel).join(', ')
    : 'Sin zona asignada';
  return `<div class="location-caption" id="intake-location-caption">
      <span>${point ? `${point.lat.toFixed(5)}, ${point.lng.toFixed(5)}` : 'Sin punto seleccionado'}</span>
      <span>${point ? `Zona: ${escapeHtml(zone?.nombre || 'fuera del mapa')} · ${escapeHtml(deptos)}` : 'Haz clic en el mapa para ubicar la emergencia'}</span>
    </div>`;
}

function updateIntakeLocationCaption() {
  const caption = document.getElementById('intake-location-caption');
  if (caption) caption.outerHTML = locationPreviewHtml();
}

function initIntakeMap() {
  const container = document.getElementById('intake-map');
  if (!container) return;
  if (!window.L) {
    container.innerHTML = '<div class="map-fallback">Leaflet no está disponible: revisa vendor/leaflet.</div>';
    return;
  }
  if (intakeMap) {
    intakeMap.remove();
    intakeMap = null;
    intakeMarker = null;
  }
  const point = currentLocation().preview;
  intakeMap = L.map(container, {
    center: point ? [point.lat, point.lng] : BOGOTA_CENTER,
    zoom: point ? 14 : BOGOTA_ZOOM,
    zoomControl: true,
    attributionControl: true
  });
  L.tileLayer('https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png', {
    maxZoom: 19,
    attribution: '&copy; OpenStreetMap · datos abiertos Bogotá'
  }).addTo(intakeMap);
  if (localitiesGeoJson) {
    L.geoJSON(localitiesGeoJson, {
      style: (feature) => {
        const zone = zoneForName(feature.properties?.nombre);
        const color = DEPT_COLORS[zone?.departamentos?.[0]] || DEPT_COLORS.sin_asignar;
        return { color, weight: 1, fillColor: color, fillOpacity: 0.07 };
      },
      interactive: false
    }).addTo(intakeMap);
  }
  if (point) {
    intakeMarker = L.marker([point.lat, point.lng], { draggable: true }).addTo(intakeMap);
    intakeMarker.on('dragend', () => {
      const position = intakeMarker.getLatLng();
      selectIntakePoint(position.lat, position.lng);
    });
  }
  intakeMap.on('click', (event) => {
    selectIntakePoint(event.latlng.lat, event.latlng.lng);
  });
  setTimeout(() => intakeMap && intakeMap.invalidateSize(), 120);
}

function selectIntakePoint(lat, lng) {
  state.intake.lat = Number(lat.toFixed(6));
  state.intake.lng = Number(lng.toFixed(6));
  const zone = zoneForPoint(state.intake.lat, state.intake.lng);
  state.intake.zone = zone ? { id: zone.id, nombre: zone.nombre, departamentos: zone.departamentos } : null;
  if (intakeMap) {
    if (!intakeMarker) {
      intakeMarker = L.marker([state.intake.lat, state.intake.lng], { draggable: true }).addTo(intakeMap);
      intakeMarker.on('dragend', () => {
        const position = intakeMarker.getLatLng();
        selectIntakePoint(position.lat, position.lng);
      });
    } else {
      intakeMarker.setLatLng([state.intake.lat, state.intake.lng]);
    }
  }
  updateIntakeLocationCaption();
}

function intakeMediaCard() {
  const media = state.intake.media;
  if (!media) return '';
  const sourceLabel = media.source === 'microfono' ? 'Grabación de micrófono' : 'Archivo de audio';
  return `<div class="file-card">
      ${icon('audio')}
      <div class="file-copy">
        <span class="file-name">${escapeHtml(media.name)}</span>
        <span class="file-meta">${escapeHtml(sourceLabel)} · ${escapeHtml(formatBytes(media.size))}</span>
      </div>
      <div class="file-actions">
        <button type="button" class="btn btn-small btn-ghost" data-action="clear-media" ${state.intake.recording ? 'disabled' : ''}>${icon('x')}Quitar</button>
      </div>
    </div>
    ${media.url ? `<audio class="audio-preview" controls preload="metadata" src="${escapeHtml(media.url)}" aria-label="Vista previa del audio seleccionado"></audio>` : ''}`;
}

function renderTextIntake() {
  const text = state.intake.text;
  const count = text.length;
  return `<div class="field">
      <div class="field-label"><label for="intake-text">Relato de la emergencia</label><span class="field-hint">Mín. ${MIN_TEXT} · Máx. ${MAX_TEXT}</span></div>
      <textarea id="intake-text" class="textarea" data-field="intake-text" maxlength="${MAX_TEXT}" placeholder="Ej.: Incendio en una vivienda de dos plantas, hay una persona atrapada en el segundo piso. El humo se observa desde la calle." aria-describedby="intake-text-help">${escapeHtml(text)}</textarea>
      <div class="text-meta">
        <span id="intake-text-help">Incluye qué ocurre, dónde y a quién afecta.</span>
        <span id="char-count" class="char-count${count >= MAX_TEXT ? ' is-over' : ''}">${count} / ${MAX_TEXT}</span>
      </div>
    </div>`;
}

function renderAudioIntake() {
  const maxMb = state.config.audioMaxMb;
  return `<p class="mode-copy">Sube una grabación de la llamada o del lugar. El backend transcribe y clasifica el contenido; esta interfaz no genera una clasificación local.</p>
    <input id="audio-file" type="file" accept="audio/*,.mp3,.wav,.m4a,.aac,.ogg,.opus,.webm,.flac,.mp4" hidden>
    <button type="button" class="dropzone${state.intake.submitting ? ' is-disabled' : ''}" data-action="choose-file" data-dropzone ${state.intake.submitting ? 'disabled' : ''}>
      ${icon('upload')}
      <strong>SOLTAR AUDIO AQUÍ</strong>
      <span>o selecciona un archivo · máx. ${maxMb} MB</span>
    </button>
    ${intakeMediaCard()}`;
}

function renderMicIntake() {
  const supported = Boolean(navigator.mediaDevices?.getUserMedia) && typeof window.MediaRecorder !== 'undefined';
  const busy = state.intake.submitting || state.intake.recordStarting;
  const recording = state.intake.recording;
  const timer = formatDuration(state.intake.recordSeconds);
  const statusText = state.intake.recordStarting ? 'SOLICITANDO PERMISO' : recording ? 'GRABANDO' : 'MICRÓFONO LISTO';
  const recordAction = recording ? 'record-stop' : 'record-start';
  return `<p class="mode-copy">Graba el relato directamente. La grabación permanece en este navegador hasta que la envías al backend para clasificarla.</p>
    <div class="recorder">
      <button type="button" class="record-button${recording ? ' is-recording' : ''}" data-action="${recordAction}" ${busy || !supported ? 'disabled' : ''} aria-label="${recording ? 'Detener grabación' : 'Iniciar grabación'}">
        ${state.intake.recordStarting ? '<span class="spinner" aria-hidden="true"></span>' : icon(recording ? 'stop' : 'mic')}
      </button>
      <div class="record-status${recording ? ' is-live' : ''}">${statusText}</div>
      <div class="record-timer" id="record-timer">${timer}</div>
      ${recording ? '<div class="record-bars" aria-hidden="true"><span></span><span></span><span></span><span></span><span></span><span></span><span></span></div>' : ''}
      <p class="record-hint">${supported ? `Duración máxima ${formatDuration(MAX_RECORD_SECONDS)}. Al detener podrás escuchar la grabación antes de clasificarla.` : 'Este navegador no expone la API de grabación o la página no se sirve en un contexto seguro.'}</p>
      ${recording ? `<div class="record-actions">
        <button type="button" class="btn btn-secondary" data-action="record-stop">${icon('stop')}Detener</button>
        <button type="button" class="btn btn-ghost" data-action="record-cancel">${icon('x')}Cancelar</button>
      </div>` : ''}
    </div>
    ${intakeMediaCard()}`;
}

function renderIngresoView() {
  const mode = state.intake.mode;
  const isText = mode === 'texto';
  const modeContent = isText ? renderTextIntake() : mode === 'audio' ? renderAudioIntake() : renderMicIntake();
  const submitDisabled = state.intake.submitting || state.intake.recordStarting;
  const submitLabel = isText ? 'Clasificar emergencia' : state.intake.recording ? 'Detener y clasificar' : 'Procesar y clasificar';
  const loadingCopy = isText
    ? 'Enviando el relato al clasificador real. No cierres esta pestaña.'
    : state.intake.media?.source === 'microfono'
      ? 'Procesando la grabación y solicitando la clasificación al backend.'
      : 'Procesando el archivo de audio y solicitando la clasificación al backend.';
  const tab = (name, label, tabIcon) => `<button type="button" class="mode-tab" id="tab-${name}" role="tab" aria-selected="${mode === name}" aria-controls="intake-form" data-action="intake-mode" data-mode="${name}">${icon(tabIcon)}<span class="mode-label">${label}</span></button>`;
  const feedback = state.intake.error
    ? `<div class="feedback" role="alert"><strong>No se pudo completar la operación</strong>${escapeHtml(state.intake.error)}<div><button type="button" class="btn btn-small btn-danger-outline" data-action="retry-intake">${icon('refresh')}Reintentar</button></div></div>`
    : '';
  const loading = state.intake.submitting
    ? `<div class="loading-box" role="status" aria-live="polite"><span class="spinner" aria-hidden="true"></span><div class="loading-copy"><strong>CLASIFICANDO</strong><span>${escapeHtml(loadingCopy)}</span></div></div>`
    : '';
  const location = currentLocation();
  const locationNote = location.error
    ? `<div class="field-error">${escapeHtml(location.error)}</div>`
    : `<p class="provider-note">Opcional. Haz clic en el mapa real de Bogotá para ubicar la emergencia; la zona y sus departamentos se asignan automáticamente.</p>`;
  return `<section aria-labelledby="intake-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Recepción · Clasificación real</span>
        <h1 id="intake-title" class="page-title">NUEVO <span class="accent">REPORTE</span></h1>
        <p class="lead">Registra la emergencia en texto, audio o voz. Revisa el resultado antes de enviarlo a las colas de atención.</p>
      </div>
      <div class="page-head-actions">
        <a class="btn btn-secondary" href="#/auditoria">${icon('history')}Auditoría</a>
        <a class="btn btn-ghost" href="#/estado">${icon('pulse')}Estado</a>
      </div>
    </div>
    <div class="intake-layout">
      <section class="panel intake-main" aria-labelledby="intake-title">
        <div class="mode-tabs" role="tablist" aria-label="Forma de ingreso">
          ${tab('texto', 'Texto', 'text')}
          ${tab('audio', 'Audio', 'audio')}
          ${tab('microfono', 'Micrófono', 'mic')}
        </div>
        <form id="intake-form" class="mode-panel" role="tabpanel" aria-labelledby="tab-${mode}" novalidate>
          ${modeContent}
          ${feedback}
          ${loading}
          <div class="intake-submit">
            <button type="submit" class="btn btn-primary${state.intake.submitting ? ' is-loading' : ''}" ${submitDisabled ? 'disabled' : ''}>${icon('spark')}${submitLabel}</button>
            <span class="muted">El clasificador y las colas se ejecutan en el backend real.</span>
          </div>
        </form>
      </section>
      <aside class="side-stack">
        <section class="panel" aria-labelledby="location-title">
          <div class="panel-head">
            <div>
              <h2 id="location-title" class="panel-title">${icon('location')}Ubicación</h2>
              <span class="panel-kicker">Opcional · mapa real</span>
            </div>
          </div>
          <div id="intake-map" class="intake-map" role="application" aria-label="Mapa de Bogotá para seleccionar la ubicación de la emergencia"></div>
          ${locationPreviewHtml()}
          ${locationNote}
        </section>
        <section class="panel" aria-labelledby="guide-title">
          <div class="panel-head">
            <div>
              <h2 id="guide-title" class="panel-title">${icon('alert')}Prioridad</h2>
              <span class="panel-kicker">Escala del clasificador</span>
            </div>
          </div>
          <div class="about-list">
            <div class="about-row"><span>1 · Crítica</span><strong>Riesgo vital inmediato</strong></div>
            <div class="about-row"><span>2 · Alta</span><strong>Riesgo significativo</strong></div>
            <div class="about-row"><span>3 · Media</span><strong>Requiere atención</strong></div>
            <div class="about-row"><span>4 · Baja</span><strong>Control o seguimiento</strong></div>
            <div class="about-row"><span>5 · Informativa</span><strong>Sin riesgo inmediato</strong></div>
          </div>
          <p class="provider-note">No se inventan datos si el backend falla. La interfaz muestra el error y permite reintentar.</p>
        </section>
      </aside>
    </div>
  </section>`;
}

function clearIntakeMedia() {
  if (state.intake.media?.url) {
    try {
      URL.revokeObjectURL(state.intake.media.url);
    } catch {
      state.intake.media = null;
    }
  }
  state.intake.media = null;
}

function acceptAudioFile(file) {
  if (!file || state.intake.submitting || state.intake.recording || state.intake.recordStarting) return;
  const name = file.name || 'audio';
  const maxBytes = state.config.audioMaxMb * 1024 * 1024;
  const audioExtension = /\.(mp3|wav|m4a|aac|ogg|opus|webm|flac|mp4)$/i.test(name);
  if (!file.type.startsWith('audio/') && !audioExtension) {
    state.intake.error = 'El archivo seleccionado no parece ser de audio. Usa MP3, WAV, M4A, OGG, OPUS, WEBM o FLAC.';
    repaint(renderIngresoView(), false);
    return;
  }
  if (!file.size) {
    state.intake.error = 'El archivo está vacío. Selecciona una grabación válida.';
    repaint(renderIngresoView(), false);
    return;
  }
  if (file.size > maxBytes) {
    state.intake.error = `El archivo supera el límite de ${state.config.audioMaxMb} MB.`;
    repaint(renderIngresoView(), false);
    return;
  }
  clearIntakeMedia();
  let url = '';
  try {
    url = URL.createObjectURL(file);
  } catch {
    url = '';
  }
  state.intake.media = {
    blob: file,
    name,
    size: file.size,
    url,
    source: 'archivo'
  };
  state.intake.mode = 'audio';
  state.intake.error = null;
  if (activeRoute.name === 'ingreso') repaint(renderIngresoView(), false);
}

function pickRecordingMime() {
  if (typeof window.MediaRecorder === 'undefined') return '';
  const options = ['audio/webm;codecs=opus', 'audio/webm', 'audio/mp4', 'audio/ogg;codecs=opus'];
  for (const option of options) {
    try {
      if (MediaRecorder.isTypeSupported(option)) return option;
    } catch {
      return '';
    }
  }
  return '';
}

function recordingErrorMessage(error) {
  const name = error?.name || '';
  if (name === 'NotAllowedError' || name === 'SecurityError') return 'El navegador bloqueó el micrófono. Concede el permiso e inténtalo de nuevo.';
  if (name === 'NotFoundError' || name === 'DevicesNotFoundError') return 'No se encontró un micrófono disponible.';
  if (name === 'NotReadableError' || name === 'TrackStartError') return 'El micrófono está ocupado o no se puede leer.';
  if (name === 'OverconstrainedError') return 'El micrófono no cumple las condiciones solicitadas.';
  return 'No se pudo iniciar la grabación. Revisa los permisos del navegador.';
}

async function startRecording() {
  if (state.intake.submitting || state.intake.recording || state.intake.recordStarting || recorderSession) return;
  if (!navigator.mediaDevices?.getUserMedia) {
    state.intake.error = 'Este navegador no permite acceder al micrófono. Usa la pestaña de audio o carga un archivo.';
    repaint(renderIngresoView(), false);
    return;
  }
  if (typeof window.MediaRecorder === 'undefined') {
    state.intake.error = 'Este navegador no soporta MediaRecorder. Carga un archivo de audio en su lugar.';
    repaint(renderIngresoView(), false);
    return;
  }
  state.intake.recordStarting = true;
  state.intake.error = null;
  repaint(renderIngresoView(), false);
  let stream = null;
  try {
    stream = await navigator.mediaDevices.getUserMedia({ audio: true });
    if (activeRoute.name !== 'ingreso') {
      stream.getTracks().forEach((track) => track.stop());
      state.intake.recordStarting = false;
      return;
    }
    const mime = pickRecordingMime();
    const recorder = mime ? new MediaRecorder(stream, { mimeType: mime }) : new MediaRecorder(stream);
    const session = {
      recorder,
      stream,
      chunks: [],
      mime: recorder.mimeType || mime || 'audio/webm',
      startedAt: Date.now(),
      timer: null,
      discard: false,
      silent: false,
      finalized: false
    };
    recorderSession = session;
    recorder.ondataavailable = (event) => {
      if (event.data && event.data.size > 0) session.chunks.push(event.data);
    };
    recorder.onstop = () => finalizeRecording(session);
    recorder.onerror = () => {
      session.discard = true;
      state.intake.error = 'La grabación se interrumpió por un error del micrófono.';
    };
    recorder.start(250);
    state.intake.recording = true;
    state.intake.recordStarting = false;
    state.intake.recordSeconds = 0;
    session.timer = setInterval(() => {
      if (!recorderSession || recorderSession !== session) return;
      const elapsed = Math.floor((Date.now() - session.startedAt) / 1000);
      state.intake.recordSeconds = elapsed;
      const timerElement = document.getElementById('record-timer');
      if (timerElement) timerElement.textContent = formatDuration(elapsed);
      if (elapsed >= MAX_RECORD_SECONDS) stopRecording();
    }, 250);
    repaint(renderIngresoView(), false);
  } catch (error) {
    if (stream) stream.getTracks().forEach((track) => track.stop());
    recorderSession = null;
    state.intake.recordStarting = false;
    state.intake.recording = false;
    state.intake.recordSeconds = 0;
    state.intake.error = recordingErrorMessage(error);
    if (activeRoute.name === 'ingreso') repaint(renderIngresoView(), false);
  }
}

function stopRecording(options = {}) {
  const session = recorderSession;
  if (!session) {
    state.intake.recording = false;
    state.intake.recordStarting = false;
    state.intake.recordSeconds = 0;
    if (options.discard) clearIntakeMedia();
    if (!options.silent && activeRoute.name === 'ingreso') repaint(renderIngresoView(), false);
    return Promise.resolve();
  }
  session.discard = session.discard || Boolean(options.discard);
  session.silent = session.silent || Boolean(options.silent);
  if (session.timer) clearInterval(session.timer);
  session.timer = null;
  if (!session.stopPromise) {
    session.stopPromise = new Promise((resolve) => {
      session.resolveStop = resolve;
    });
  }
  if (session.recorder.state !== 'inactive') {
    try {
      if (typeof session.recorder.requestData === 'function') {
        session.recorder.requestData();
      }
    } catch {}
    try {
      session.recorder.stop();
    } catch {
      finalizeRecording(session);
    }
  } else {
    finalizeRecording(session);
  }
  if (session.discard) {
    state.intake.recording = false;
    state.intake.recordStarting = false;
    state.intake.recordSeconds = 0;
    if (!session.silent && activeRoute.name === 'ingreso') repaint(renderIngresoView(), false);
  }
  return session.stopPromise;
}

function finalizeRecording(session) {
  if (!session || session.finalized) return;
  session.finalized = true;
  if (session.timer) clearInterval(session.timer);
  session.timer = null;
  session.stream.getTracks().forEach((track) => track.stop());
  if (recorderSession === session) recorderSession = null;
  state.intake.recording = false;
  state.intake.recordStarting = false;
  state.intake.recordSeconds = 0;
  if (!session.discard && session.chunks.length) {
    const mime = session.mime || session.chunks[0]?.type || 'audio/webm';
    const blob = new Blob(session.chunks, { type: mime });
    if (blob.size > 0) {
      clearIntakeMedia();
      let url = '';
      try {
        url = URL.createObjectURL(blob);
      } catch {
        url = '';
      }
      const extension = mime.includes('mp4') ? 'm4a' : mime.includes('ogg') ? 'ogg' : 'webm';
      state.intake.media = {
        blob,
        name: `grabacion-${Date.now()}.${extension}`,
        size: blob.size,
        url,
        source: 'microfono'
      };
      state.intake.error = null;
    } else {
      state.intake.error = 'La grabación quedó vacía. Inténtalo de nuevo.';
    }
  } else if (!session.discard) {
    state.intake.error = 'No se recibió audio del micrófono. Revisa el dispositivo e inténtalo de nuevo.';
  }
  if (typeof session.resolveStop === 'function') session.resolveStop();
  if (!session.silent && activeRoute.name === 'ingreso') repaint(renderIngresoView(), false);
}

function normalizeClassification(payload, fallbackText, origin, coordinates) {
  const objects = candidateObjects(payload);
  const severity = normalizeSeverity(pickValue(objects, ['severidad', 'severity', 'prioridad', 'priority', 'nivel', 'urgencia', 'urgency']));
  const departments = normalizeDepartments(pickValue(objects, ['departamentos', 'departamento', 'department', 'departments', 'categoria', 'category', 'servicio', 'area', 'dependencia']));
  const confidence = normalizeConfidence(pickValue(objects, ['confianza', 'confidence', 'probabilidad', 'probability', 'score']));
  const justification = stringValue(pickValue(objects, ['justificacion', 'justificación', 'reasoning', 'razon', 'razón', 'motivo', 'explanation', 'explicacion', 'rationale']));
  const report = stringValue(pickValue(objects, ['informe', 'reporte', 'report', 'resumen', 'summary', 'detalle', 'analisis', 'análisis']));
  const transcript = stringValue(pickValue(objects, ['transcripcion', 'transcripción', 'transcript', 'texto_transcrito', 'texto_original'])) || (origin === 'texto' ? '' : fallbackText || '');
  const text = stringValue(pickValue(objects, ['texto', 'relato', 'descripcion', 'descripción', 'texto_original', 'original_text'])) || fallbackText || '';
  const identifier = stringValue(pickValue(objects, ['id', 'emergencia_id', 'reporte_id', 'folio', 'classification_id']));
  const provider = stringValue(pickValue(objects, ['proveedor', 'provider', 'llm_provider'])) || '';
  const model = stringValue(pickValue(objects, ['modelo', 'model', 'llm_model'])) || '';
  const latency = firstNumber(pickValue(objects, ['latencia_ms', 'latency_ms', 'latencia', 'latency', 'tiempo_ms']));
  const dateValue = pickValue(objects, ['fecha', 'timestamp', 'created_at', 'registrado_en', 'fecha_clasificacion']);
  const date = dateValue && !Number.isNaN(new Date(dateValue).getTime()) ? new Date(dateValue).toISOString() : new Date().toISOString();
  if (severity === null) throw new AppError('La respuesta del clasificador no incluye una severidad válida entre 1 y 5.', { type: 'invalid' });
  if (!departments.length) throw new AppError('La respuesta del clasificador no incluye un departamento de atención reconocible.', { type: 'invalid' });
  return {
    localId: uid('HIS'),
    id: identifier || uid('REP'),
    texto: text,
    transcripcion: transcript || null,
    informe: report || justification || '',
    justificacion: justification || '',
    severidad: severity,
    departamentos: departments,
    confianza: confidence,
    fecha: date,
    proveedor: provider,
    modelo: model,
    latencia_ms: latency,
    origen: origin,
    x: coordinates?.x ?? null,
    y: coordinates?.y ?? null,
    lat: coordinates?.lat ?? null,
    lng: coordinates?.lng ?? null,
    zona: state.intake.zone?.id || null,
    enqueued: null,
    raw: payload
  };
}

function extractTranscript(payload) {
  if (typeof payload === 'string') return payload.trim();
  const objects = candidateObjects(payload);
  return stringValue(pickValue(objects, ['transcripcion', 'transcripción', 'transcript', 'texto_transcrito', 'texto', 'text']));
}

function payloadHasSeverity(payload) {
  const objects = candidateObjects(payload);
  return normalizeSeverity(pickValue(objects, ['severidad', 'severity', 'prioridad', 'priority', 'nivel', 'urgencia', 'urgency'])) !== null;
}

function classifyTextRequest(text, coordinates, origin = 'texto') {
  // El clasificador solo recibe texto; la ubicación viaja al motor al encolar.
  const body = { texto: text };
  return apiRequest(endpointFor('clasificar'), {
    method: 'POST',
    body,
    timeout: 90000
  });
}

function requestAudioClassification(media, coordinates, origin) {
  const form = new FormData();
  form.append('archivo', media.blob, media.name || 'audio');
  return apiRequest(endpointFor('audio'), {
    method: 'POST',
    body: form,
    timeout: 120000
  });
}

function resetIntake() {
  if (recorderSession) stopRecording({ discard: true, silent: true });
  clearIntakeMedia();
  state.intake = {
    mode: 'texto',
    text: '',
    media: null,
    lat: null,
    lng: null,
    zone: null,
    submitting: false,
    error: null,
    recording: false,
    recordStarting: false,
    recordSeconds: 0
  };
}

async function submitIntake() {
  if (state.intake.submitting) return;
  if (recorderSession) {
    await stopRecording({ silent: true });
  }
  const ubicacion = currentLocation();
  if (ubicacion.error) {
    state.intake.error = ubicacion.error;
    repaint(renderIngresoView(), false);
    return;
  }
  const mode = state.intake.mode;
  const text = state.intake.text.trim();
  if (mode === 'texto' && text.length < MIN_TEXT) {
    state.intake.error = `El relato debe tener al menos ${MIN_TEXT} caracteres para poder clasificarlo.`;
    repaint(renderIngresoView(), false);
    return;
  }
  if (mode !== 'texto' && !state.intake.media) {
    state.intake.error = mode === 'microfono' ? 'Graba un audio antes de clasificar.' : 'Selecciona un archivo de audio antes de clasificar.';
    repaint(renderIngresoView(), false);
    return;
  }
  const requestRouteToken = routeToken;
  state.intake.submitting = true;
  state.intake.error = null;
  repaint(renderIngresoView(), false);
  let draft = null;
  try {
    if (mode === 'texto') {
      const payload = await classifyTextRequest(text, ubicacion.value, 'texto');
      draft = normalizeClassification(payload, text, 'texto', ubicacion.value);
    } else {
      const media = state.intake.media;
      const origin = media.source === 'microfono' ? 'microfono' : 'audio';
      const payload = await requestAudioClassification(media, ubicacion.value, origin);
      const transcript = extractTranscript(payload);
      if (payloadHasSeverity(payload)) {
        try {
          draft = normalizeClassification(payload, transcript, origin, ubicacion.value);
        } catch (error) {
          if (!transcript) throw error;
          const classified = await classifyTextRequest(transcript, ubicacion.value, origin);
          draft = normalizeClassification(classified, transcript, origin, ubicacion.value);
        }
      } else if (transcript) {
        const classified = await classifyTextRequest(transcript, ubicacion.value, origin);
        draft = normalizeClassification(classified, transcript, origin, ubicacion.value);
      } else {
        throw new AppError('El backend no devolvió una transcripción ni una clasificación utilizable para el audio.', { type: 'invalid' });
      }
      if (!draft.transcripcion) draft.transcripcion = transcript || null;
    }
    state.draft = draft;
    persistDraft();
    state.enqueue = { loading: false, error: null };
    try {
      await enqueueDraft();
      await loadQueues({ silent: true });
    } catch {}
    state.intake.submitting = false;
    toast('success', 'Clasificación completada', `Severidad ${draft.severidad} · ${draft.departamentos.map(departmentLabel).join(', ')}`);
    resetIntake();
    navigate('#/resultado');
  } catch (error) {
    state.intake.submitting = false;
    state.intake.error = readableError(error);
    if (requestRouteToken === routeToken && activeRoute.name === 'ingreso') repaint(renderIngresoView(), false);
    else toast('error', 'No se pudo clasificar', state.intake.error);
  }
}

function severityTag(severity) {
  if (!severity) return '<span class="sev-tag">SIN NIVEL</span>';
  return `<span class="sev-tag sev-${severity}">SEV ${severity} · ${escapeHtml(SEVERITIES[severity].short)}</span>`;
}

function navigate(hash) {
  if (location.hash === hash) handleRoute();
  else location.hash = hash;
}

function confidenceBlock(confidence) {
  const percent = confidence === null || confidence === undefined ? null : Math.round(confidence * 100);
  const activeSegments = percent === null ? 0 : Math.round(percent / 10);
  const low = percent === null || percent < 60;
  const segments = Array.from({ length: 10 }, (_, index) => `<span class="confidence-seg${index < activeSegments ? ' is-on' : ''}${index < activeSegments && low ? ' is-low' : ''}"></span>`).join('');
  return `<div class="confidence-block">
    <div class="confidence-head"><span>Confianza del clasificador</span><strong class="${low ? 'is-low' : ''}">${percent === null ? 'N/D' : `${percent}%`}</strong></div>
    <div class="confidence-track" role="img" aria-label="${percent === null ? 'Confianza no informada' : `Confianza ${percent} por ciento`}">${segments}</div>
    <p class="confidence-caption">${percent === null ? 'El backend no informó un valor de confianza.' : low ? 'Confianza baja: conviene que una persona revise el reporte antes de movilizar recursos.' : 'Confianza informada por el backend. La revisión humana sigue siendo recomendada.'}</p>
  </div>`;
}

function renderResultadoView() {
  const draft = state.draft;
  if (!draft) {
    return `<section aria-labelledby="result-empty-title">
      <div class="page-head">
        <div class="page-head-main">
          <span class="eyebrow">Revisión</span>
          <h1 id="result-empty-title" class="page-title">SIN <span class="accent">RESULTADO</span></h1>
        </div>
      </div>
      <div class="state-panel">
        ${icon('spark')}
        <h2>NO HAY UNA CLASIFICACIÓN RECIENTE</h2>
        <p>Inicia un nuevo reporte. Todas las acciones quedan registradas en la auditoría de PostgreSQL.</p>
        <div class="state-actions">
          <a class="btn btn-primary" href="#/ingreso">${icon('plus')}Nuevo reporte</a>
          <a class="btn btn-secondary" href="#/auditoria">${icon('history')}Abrir auditoría</a>
        </div>
      </div>
    </section>`;
  }
  const severity = draft.severidad;
  const severityInfo = SEVERITIES[severity] || { label: 'Sin nivel', short: 'SIN NIVEL' };
  const departments = Array.isArray(draft.departamentos) ? draft.departamentos : [];
  const confidence = typeof draft.confianza === 'number' ? draft.confianza : normalizeConfidence(draft.confianza);
  const lowConfidence = confidence === null || confidence < 0.6;
  const report = String(draft.informe || '').trim();
  const original = String(draft.texto || '').trim();
  const transcript = String(draft.transcripcion || '').trim();
  const enqueued = draft.enqueued;
  const hasLocation = Number.isFinite(draft.lat) && Number.isFinite(draft.lng);
  const coordinates = hasLocation
    ? `${Number(draft.lat).toFixed(5)}, ${Number(draft.lng).toFixed(5)}${draft.zona ? ` · ${draft.zona.replace(/_/g, ' ')}` : ''}`
    : Number.isInteger(draft.x) && Number.isInteger(draft.y) ? `${draft.x} · ${draft.y}` : 'Sin ubicación';
  const enqueueError = state.enqueue.error
    ? `<div class="feedback" role="alert"><strong>No se pudo encolar</strong>${escapeHtml(state.enqueue.error)}</div>`
    : '';
  const enqueuedContent = enqueued
    ? `<div class="enqueue-success">
        <strong>Emergencia encolada</strong>
        ${enqueued.id ? `<span class="enqueue-id">${escapeHtml(enqueued.id)}</span>` : ''}
        <p>Enviada al backend real de colas. ${departments.length > 1 ? 'La atención se gestiona de forma independiente en cada departamento.' : ''}</p>
      </div>
      <div class="action-row">
        <a class="btn btn-primary" href="#/colas">${icon('queues')}Ver cola</a>
        ${hasLocation || (Number.isInteger(draft.x) && Number.isInteger(draft.y)) ? '<a class="btn btn-secondary" href="#/mapa">' + icon('map') + 'Ver mapa</a>' : ''}
      </div>`
    : `<p class="panel-sub">Al encolar, el reporte se enviará a ${departments.length > 1 ? 'las colas de ' + departments.map(departmentLabel).join(' y ') : 'la cola de ' + departmentLabel(departments[0])}.</p>
      <div class="chip-row">${departments.map(deptChip).join('')}</div>
      <p class="provider-note">Se enviará al motor C++ con <span class="mono">POST /api/emergencias</span>.</p>
      ${enqueueError}
      <button type="button" class="btn btn-primary btn-block${state.enqueue.loading ? ' is-loading' : ''}" data-action="result-enqueue" ${state.enqueue.loading ? 'disabled' : ''}>${icon('send')}${state.enqueue.loading ? 'Enviando…' : 'Encolar emergencia'}</button>`;
  return `<section aria-labelledby="result-title">
    <div class="page-head">
      <div class="page-head-main">
        <a class="back-link" href="#/ingreso">${icon('left')}Volver al ingreso</a>
        <span class="eyebrow">Revisión · Resultado del clasificador</span>
        <h1 id="result-title" class="page-title">REVISIÓN DE <span class="accent">EMERGENCIA</span></h1>
        <p class="lead">Verifica la severidad y los departamentos asignados. Puedes encolar el reporte o corregir el relato antes de continuar.</p>
      </div>
      <div class="page-head-actions">
        <button type="button" class="btn btn-secondary" data-action="result-copy">${icon('copy')}Copiar informe</button>
        <button type="button" class="btn btn-ghost" data-action="result-new">${icon('plus')}Nuevo</button>
      </div>
    </div>
    <div class="result-layout">
      <div class="detail-main">
        <section class="panel">
          <div class="result-hero">
            <div class="severity-tile sev-${severity}">
              <span class="label-mono">SEVERIDAD</span>
              <span class="severity-num">${severity}</span>
              <span class="badge ${severity === 1 ? 'badge-danger' : severity === 2 ? 'badge-warn' : severity === 3 ? 'badge-gold' : severity === 4 ? 'badge-info' : 'badge-muted'}">${escapeHtml(severityInfo.label.toUpperCase())}</span>
            </div>
            <div class="result-summary">
              <span class="eyebrow">Clasificación completada</span>
              <h2>EMERGENCIA ${escapeHtml(severityInfo.label.toUpperCase())}</h2>
              <div class="chip-row">${departments.map(deptChip).join('')}</div>
              ${original ? `<p class="lead">${escapeHtml(truncate(original, 260))}</p>` : ''}
            </div>
          </div>
          ${lowConfidence ? `<div class="review-banner">${icon('alert')}<p><strong>Revisión humana recomendada.</strong> ${confidence === null ? 'No se informó la confianza de la clasificación.' : 'La confianza está por debajo del 60 %. Comprueba severidad y departamentos antes de movilizar recursos.'}</p></div>` : ''}
          ${confidenceBlock(confidence)}
          <dl class="result-meta">
            <div><dt>Folio / ID</dt><dd>${escapeHtml(draft.id || '—')}</dd></div>
            <div><dt>Fecha</dt><dd>${escapeHtml(formatDate(draft.fecha))}</dd></div>
            <div><dt>Proveedor</dt><dd>${escapeHtml(draft.proveedor || state.config.provider || '—')}</dd></div>
            <div><dt>Modelo</dt><dd>${escapeHtml(draft.modelo || 'No informado')}</dd></div>
            <div><dt>Latencia</dt><dd>${escapeHtml(formatLatency(draft.latencia_ms))}</dd></div>
            <div><dt>Origen</dt><dd>${escapeHtml(draft.origen || 'texto')}</dd></div>
            <div><dt>Coordenadas</dt><dd>${escapeHtml(coordinates)}</dd></div>
            <div><dt>Departamentos</dt><dd>${escapeHtml(departments.map(departmentLabel).join(', ') || '—')}</dd></div>
          </dl>
        </section>
        <section class="panel">
          <div class="panel-head">
            <div>
              <h2 class="panel-title">${icon('file')}Informe del clasificador</h2>
              <span class="panel-kicker">Salida del backend</span>
            </div>
          </div>
          ${report ? `<div class="report-text">${escapeHtml(report)}</div>` : '<div class="empty-inline">El backend no devolvió un informe textual.</div>'}
          ${draft.justificacion && draft.justificacion !== report ? `<div class="report-block"><h3>Justificación</h3><div class="report-text">${escapeHtml(draft.justificacion)}</div></div>` : ''}
        </section>
        <section class="panel">
          <div class="panel-head">
            <div>
              <h2 class="panel-title">${icon('text')}Relato original</h2>
              <span class="panel-kicker">Entrada conservada para auditoría</span>
            </div>
          </div>
          ${original ? `<div class="report-text">${escapeHtml(original)}</div>` : '<div class="empty-inline">No hay un relato de texto asociado.</div>'}
          ${transcript && transcript !== original ? `<div class="report-block"><h3>Transcripción</h3><div class="report-text">${escapeHtml(transcript)}</div></div>` : ''}
        </section>
      </div>
      <aside class="result-side">
        <section class="panel panel--accent">
          <div class="panel-head">
            <div>
              <h2 class="panel-title">${icon('send')}Encolar</h2>
              <span class="panel-kicker">API real de colas</span>
            </div>
            <span class="badge badge-info">REAL</span>
          </div>
          <div class="enqueue-box">${enqueuedContent}</div>
        </section>
        <section class="panel">
          <div class="panel-head">
            <div>
              <h2 class="panel-title">${icon('gear')}Acciones</h2>
              <span class="panel-kicker">Todo queda auditado</span>
            </div>
          </div>
          <div class="result-actions">
            <button type="button" class="btn btn-secondary btn-block" data-action="result-reuse">${icon('refresh')}Corregir y reclasificar</button>
            <button type="button" class="btn btn-ghost btn-block" data-action="result-new">${icon('plus')}Nuevo reporte</button>
            <a class="btn btn-ghost btn-block" href="#/auditoria">${icon('history')}Abrir auditoría</a>
          </div>
          <p class="provider-note">La clasificación y el encolado usan los servicios reales del motor C++.</p>
        </section>
      </aside>
    </div>
  </section>`;
}

function buildEnqueuePayload(draft) {
  const departments = draft.departamentos || [];
  const classification = {
    departamento: departments[0] || null,
    departamentos: departments,
    severidad: draft.severidad,
    confianza: draft.confianza ?? null,
    justificacion: draft.justificacion || '',
    informe: draft.informe || ''
  };
  const body = {
    reporte_id: draft.id,
    texto: draft.texto || '',
    transcripcion: draft.transcripcion || null,
    clasificacion: classification,
    severidad: draft.severidad,
    departamentos: departments,
    confianza: draft.confianza ?? null,
    informe: draft.informe || '',
    origen: draft.origen || 'texto',
    proveedor: draft.proveedor || '',
    modelo: draft.modelo || '',
    fecha: draft.fecha
  };
  if (Number.isFinite(draft.lat) && Number.isFinite(draft.lng)) {
    body.lat = draft.lat;
    body.lng = draft.lng;
    body.zona = draft.zona || null;
    body.ubicacion = { lat: draft.lat, lng: draft.lng };
  } else if (Number.isInteger(draft.x) && Number.isInteger(draft.y)) {
    body.x = draft.x;
    body.y = draft.y;
    body.ubicacion = { x: draft.x, y: draft.y };
  }
  return body;
}

function extractRemoteId(payload) {
  const objects = candidateObjects(payload);
  return stringValue(pickValue(objects, ['id', 'emergencia_id', 'reporte_id', 'queue_id', 'folio', 'codigo']));
}

async function enqueueDraft() {
  if (!state.draft || state.enqueue.loading || state.draft.enqueued) return;
  if (!state.draft.departamentos?.length) {
    state.enqueue.error = 'No hay departamentos asignados para encolar esta emergencia.';
    repaint(renderResultadoView(), false);
    return;
  }
  state.enqueue.loading = true;
  state.enqueue.error = null;
  repaint(renderResultadoView(), false);
  try {
    const payload = await apiRequest(endpointFor('emergencias'), {
      method: 'POST',
      body: buildEnqueuePayload(state.draft),
      timeout: 45000
    });
    const result = { id: extractRemoteId(payload) };
    state.draft.enqueued = {
      id: result.id || null,
      at: new Date().toISOString()
    };
    persistDraft();
    state.enqueue.loading = false;
    state.enqueue.error = null;
    if (activeRoute.name === 'resultado') repaint(renderResultadoView(), false);
    toast('success', 'Emergencia encolada', result.id ? `Folio ${result.id}.` : 'El backend confirmó el encolado sin devolver un folio.');
  } catch (error) {
    state.enqueue.loading = false;
    state.enqueue.error = readableError(error);
    if (activeRoute.name === 'resultado') repaint(renderResultadoView(), false);
    toast('error', 'No se pudo encolar', state.enqueue.error);
  }
}

async function copyText(value) {
  const text = String(value ?? '');
  if (!text) throw new AppError('No hay contenido para copiar.', { type: 'validation' });
  if (navigator.clipboard?.writeText) {
    try {
      await navigator.clipboard.writeText(text);
      return;
    } catch {}
  }
  const area = document.createElement('textarea');
  area.value = text;
  area.setAttribute('readonly', '');
  area.style.position = 'fixed';
  area.style.left = '-9999px';
  document.body.appendChild(area);
  area.select();
  const copied = document.execCommand('copy');
  area.remove();
  if (!copied) throw new AppError('El navegador bloqueó el acceso al portapapeles.', { type: 'validation' });
}

function draftCopyText(draft) {
  const lines = [
    `SGE · ${draft.id || 'Reporte'}`,
    `Severidad: ${draft.severidad}`,
    `Departamentos: ${(draft.departamentos || []).map(departmentLabel).join(', ')}`,
    `Fecha: ${formatDate(draft.fecha)}`,
    draft.informe ? `\nINFORME\n${draft.informe}` : '',
    draft.texto ? `\nRELATO ORIGINAL\n${draft.texto}` : '',
    draft.transcripcion && draft.transcripcion !== draft.texto ? `\nTRANSCRIPCIÓN\n${draft.transcripcion}` : ''
  ];
  return lines.filter(Boolean).join('\n');
}

function editDraftInIntake() {
  const draft = state.draft;
  if (!draft) return;
  resetIntake();
  state.intake.mode = 'texto';
  state.intake.text = draft.texto || draft.transcripcion || '';
  state.intake.lat = Number.isFinite(draft.lat) ? draft.lat : null;
  state.intake.lng = Number.isFinite(draft.lng) ? draft.lng : null;
  navigate('#/ingreso');
}

function startNewReport() {
  state.draft = null;
  persistDraft();
  state.enqueue = { loading: false, error: null };
  resetIntake();
  navigate('#/ingreso');
}

function attendanceValue(value) {
  if (value === true) return true;
  if (value === false || value === null || value === undefined) return false;
  if (isObject(value)) {
    if (typeof value.atendida === 'boolean') return value.atendida;
    if (typeof value.done === 'boolean') return value.done;
    const status = normalizeKey(value.estado ?? value.status ?? value.state);
    return /^(atendid|resuelt|cerrad|complet|done|closed)/.test(status);
  }
  const key = normalizeKey(value);
  return /^(atendid|resuelt|cerrad|complet|true|si|yes|done|closed)/.test(key);
}

function parseAttendances(raw, departments, hint) {
  const result = {};
  const objects = candidateObjects(raw);
  const mark = (key) => {
    const normalized = normalizeDepartmentToken(key);
    if (normalized) result[normalized] = true;
  };
  for (const object of objects) {
    const map = object.atenciones ?? object.atendida_por_departamento ?? object.estado_por_departamento ?? object.estados;
    if (isObject(map)) {
      Object.entries(map).forEach(([key, value]) => {
        if (attendanceValue(value)) mark(key);
      });
    } else if (Array.isArray(map)) {
      map.forEach((entry) => {
        if (typeof entry === 'string') mark(entry);
        else if (isObject(entry)) mark(entry.departamento ?? entry.department ?? entry.nombre ?? entry.name);
      });
    }
    const attendedBy = object.atendida_por ?? object.atendido_por ?? object.attended_by;
    if (typeof attendedBy === 'string') mark(attendedBy);
    if (Array.isArray(attendedBy)) attendedBy.forEach((entry) => mark(typeof entry === 'string' ? entry : entry?.departamento));
    if (attendanceValue(object.atendida ?? object.atendido ?? object.done)) {
      if (hint) mark(hint);
      else departments.forEach(mark);
    }
    const status = normalizeKey(object.estado ?? object.status ?? object.state);
    if (/^(atendid|resuelt|cerrad|complet|done|closed)/.test(status)) {
      if (hint) mark(hint);
      else departments.forEach(mark);
    }
  }
  return result;
}

function normalizeLatLng(value) {
  if (value === null || value === undefined || value === '') return null;
  const number = Number(value);
  return Number.isFinite(number) ? number : null;
}

function extractCoordinates(objects) {
  const source = pickValue(objects, ['ubicacion', 'coordenadas', 'coords', 'location', 'position']);
  let x = null;
  let y = null;
  if (Array.isArray(source) && source.length >= 2) {
    x = normalizeCoordinate(source[0]);
    y = normalizeCoordinate(source[1]);
  } else if (isObject(source)) {
    x = normalizeCoordinate(source.x ?? source.X ?? source.coord_x);
    y = normalizeCoordinate(source.y ?? source.Y ?? source.coord_y);
  }
  if (x === null) x = normalizeCoordinate(pickValue(objects, ['x', 'coord_x', 'coordenada_x', 'pos_x']));
  if (y === null) y = normalizeCoordinate(pickValue(objects, ['y', 'coord_y', 'coordenada_y', 'pos_y']));
  const lat = normalizeLatLng(pickValue(objects, ['lat', 'latitud', 'latitude']));
  const lng = normalizeLatLng(pickValue(objects, ['lng', 'lon', 'longitud', 'longitude']));
  return { x, y, lat: lat !== null && lng !== null ? lat : null, lng: lat !== null && lng !== null ? lng : null };
}

function normalizeQueueItem(raw, hint) {
  if (!isObject(raw)) return null;
  const objects = candidateObjects(raw);
  const text = stringValue(pickValue(objects, ['texto', 'descripcion', 'descripción', 'relato', 'resumen', 'summary', 'detalle', 'reporte_texto', 'original_text']));
  const identifier = stringValue(pickValue(objects, ['id', 'emergencia_id', 'reporte_id', 'queue_id', 'folio', 'codigo']));
  const severity = normalizeSeverity(pickValue(objects, ['severidad', 'severity', 'prioridad', 'priority', 'nivel', 'urgencia', 'urgency']));
  if (!identifier && !text && severity === null) return null;
  const departments = normalizeDepartments(pickValue(objects, ['departamentos', 'departamento', 'department', 'departments', 'categoria', 'servicio', 'area', 'dependencia']));
  if (hint) {
    const normalizedHint = normalizeDepartmentToken(hint);
    if (normalizedHint && !departments.includes(normalizedHint)) departments.push(normalizedHint);
  }
  if (!departments.length) departments.push('sin_asignar');
  const coordinates = extractCoordinates(objects);
  const dateValue = pickValue(objects, ['fecha', 'timestamp', 'created_at', 'registrado_en', 'fecha_reporte', 'hora']);
  const parsedDate = dateValue ? new Date(dateValue) : null;
  const fallbackId = `LOCAL-${normalizeKey(text).slice(0, 20).toUpperCase() || 'SIN-ID'}`;
  const unitValue = pickValue(objects, ['unidad', 'unit', 'unidad_asignada', 'recurso']);
  const unit = stringValue(unitValue);
  return {
    id: identifier || fallbackId,
    reporte_id: stringValue(pickValue(objects, ['reporte_id', 'report_id'])) || identifier || null,
    texto: text,
    transcripcion: stringValue(pickValue(objects, ['transcripcion', 'transcript', 'texto_transcrito'])) || null,
    informe: stringValue(pickValue(objects, ['informe', 'reporte', 'report', 'analisis', 'análisis'])) || '',
    justificacion: stringValue(pickValue(objects, ['justificacion', 'reasoning', 'motivo'])) || '',
    severidad: severity,
    departamentos: departments,
    confianza: normalizeConfidence(pickValue(objects, ['confianza', 'confidence', 'probabilidad', 'probability', 'score'])),
    fecha: parsedDate && !Number.isNaN(parsedDate.getTime()) ? parsedDate.toISOString() : new Date().toISOString(),
    origen: stringValue(pickValue(objects, ['origen', 'origin', 'source'])) || 'texto',
    x: coordinates.x,
    y: coordinates.y,
    lat: coordinates.lat,
    lng: coordinates.lng,
    zona: stringValue(pickValue(objects, ['zona', 'localidad', 'zona_id'])) || null,
    zona_nombre: stringValue(pickValue(objects, ['zona_nombre', 'localidad_nombre'])) || null,
    departamento_zona: stringValue(pickValue(objects, ['departamento_zona'])) || null,
    simulada: Boolean(pickValue(objects, ['simulada', 'simulado'])) || stringValue(pickValue(objects, ['origen'])) === 'simulacion',
    ruta: isObject(raw.ruta) ? raw.ruta : null,
    despachos: Array.isArray(raw.despachos) ? raw.despachos.filter(isObject) : [],
    estado_operativo: stringValue(pickValue(objects, ['estado_operativo'])) || 'pendiente',
    eta_min: firstNumber(pickValue(objects, ['eta_min', 'eta', 'minutos_llegada'])),
    atenciones: parseAttendances(raw, departments, hint),
    unidad: unit || null,
    raw
  };
}

function mergeQueueItems(map, item) {
  if (!item) return;
  const existing = map.get(item.id);
  if (!existing) {
    map.set(item.id, item);
    return;
  }
  existing.departamentos = Array.from(new Set([...existing.departamentos, ...item.departamentos]));
  existing.atenciones = { ...existing.atenciones, ...item.atenciones };
  existing.texto = existing.texto || item.texto;
  existing.informe = existing.informe || item.informe;
  existing.transcripcion = existing.transcripcion || item.transcripcion;
  existing.unidad = existing.unidad || item.unidad;
  if (existing.confianza === null) existing.confianza = item.confianza;
  if (existing.x === null && item.x !== null) {
    existing.x = item.x;
    existing.y = item.y;
  }
  if (existing.lat === null && item.lat !== null) {
    existing.lat = item.lat;
    existing.lng = item.lng;
  }
  existing.zona = existing.zona || item.zona;
  existing.zona_nombre = existing.zona_nombre || item.zona_nombre;
  existing.departamento_zona = existing.departamento_zona || item.departamento_zona;
  existing.ruta = existing.ruta || item.ruta;
  existing.eta_min = existing.eta_min ?? item.eta_min;
  existing.simulada = existing.simulada || item.simulada;
  if (item.despachos?.length) existing.despachos = item.despachos;
  if (item.estado_operativo && item.estado_operativo !== 'pendiente') {
    existing.estado_operativo = item.estado_operativo;
  }
  if ((item.severidad || 99) < (existing.severidad || 99)) {
    existing.severidad = item.severidad;
    existing.fecha = item.fecha;
  }
}

/**
 * Normaliza la respuesta de `/api/colas` a una lista de emergencias.
 *
 * El ORDEN de prioridad no se calcula en el navegador: el motor C++ ya entrega cada
 * departamento ordenado por su cola con prioridad (`std::priority_queue<Usuario>`). Aquí
 * solo se transforma el JSON en objetos planos y se combinan las filas repetidas de un
 * mismo reporte (por ejemplo, la misma emergencia en dos departamentos).
 *
 * @param {Object} payload Respuesta de la API de colas.
 * @returns {Array<Object>} Reportes normalizados.
 */
function normalizeQueuePayload(payload) {
  const map = new Map();
  const departmentKeys = Object.keys(DEPARTMENTS);
  const add = (raw, hint) => {
    const item = normalizeQueueItem(raw, hint);
    if (item) mergeQueueItems(map, item);
  };
  const visit = (node, hint, depth) => {
    if (depth > 4 || node === null || node === undefined) return;
    if (Array.isArray(node)) {
      node.forEach((entry) => visit(entry, hint, depth + 1));
      return;
    }
    if (!isObject(node)) return;
    const envelopeDepartment = normalizeDepartments(pickValue([node], ['departamento', 'department', 'servicio', 'categoria']))[0];
    const effectiveHint = envelopeDepartment || hint;
    for (const key of ['emergencias', 'items', 'pendientes', 'reportes', 'queue', 'entries']) {
      if (Array.isArray(node[key])) {
        node[key].forEach((entry) => visit(entry, effectiveHint, depth + 1));
      }
    }
    if (isObject(node.colas)) {
      Object.entries(node.colas).forEach(([key, value]) => visit(value, normalizeDepartmentToken(key) || effectiveHint, depth + 1));
    }
    if (isObject(node.queues)) {
      Object.entries(node.queues).forEach(([key, value]) => visit(value, normalizeDepartmentToken(key) || effectiveHint, depth + 1));
    }
    for (const key of departmentKeys) {
      if (Array.isArray(node[key])) visit(node[key], key, depth + 1);
    }
    if (Array.isArray(node.data)) visit(node.data, effectiveHint, depth + 1);
    else if (isObject(node.data)) visit(node.data, effectiveHint, depth + 1);
    const looksLikeItem = Boolean(
      node.severidad ?? node.severity ?? node.prioridad ?? node.descripcion ?? node.texto ?? node.emergencia_id ?? node.reporte_id
    );
    if (looksLikeItem) add(node, effectiveHint);
  };
  visit(payload, null, 0);
  const items = Array.from(map.values());
  for (const item of items) {
    for (const [key, enabled] of Object.entries(state.attendedOverrides)) {
      const separator = key.lastIndexOf('|');
      if (separator === -1) continue;
      const id = key.slice(0, separator);
      const department = key.slice(separator + 1);
      if (enabled && id === item.id && item.departamentos.includes(department)) item.atenciones[department] = true;
    }
  }
  return items;
}

function normalizeUnit(raw) {
  if (!isObject(raw)) return null;
  const objects = candidateObjects(raw);
  const id = stringValue(pickValue(objects, ['id', 'codigo', 'unidad_id', 'identifier']));
  const name = stringValue(pickValue(objects, ['nombre', 'name', 'unidad', 'label']));
  if (!id && !name) return null;
  const coordinates = extractCoordinates(objects);
  const department = normalizeDepartments(pickValue(objects, ['departamento', 'department', 'servicio', 'tipo']))[0] || 'sin_asignar';
  const availableValue = pickValue(objects, ['disponible', 'available', 'activa', 'active']);
  const status = stringValue(pickValue(objects, ['estado', 'status', 'situacion'])) || (availableValue === false ? 'no disponible' : 'disponible');
  return {
    id: id || name,
    nombre: name || id,
    departamento: department,
    estado: status,
    disponible: availableValue === false ? false : !/no disponible|fuera de servicio|ocupad|inactivo/i.test(status),
    x: coordinates.x,
    y: coordinates.y,
    lat: coordinates.lat,
    lng: coordinates.lng,
    zona: stringValue(pickValue(objects, ['zona', 'localidad', 'zona_id'])) || null,
    zona_nombre: stringValue(pickValue(objects, ['zona_nombre', 'localidad_nombre'])) || null,
    efectividad: firstNumber(pickValue(objects, ['efectividad', 'effectiveness'])),
    velocidad: firstNumber(pickValue(objects, ['velocidad', 'speed'])),
    actividad: stringValue(pickValue(objects, ['actividad'])) || 'disponible',
    emergencia_id: stringValue(pickValue(objects, ['emergencia_id'])) || null,
    restante_seg: firstNumber(pickValue(objects, ['restante_seg', 'restante'])),
    ruta: isObject(raw.ruta) ? raw.ruta : null,
    eta_min: firstNumber(pickValue(objects, ['eta_min'])),
    raw
  };
}

function normalizeUnitsPayload(payload) {
  const list = [];
  const visit = (node) => {
    if (Array.isArray(node)) {
      node.forEach(visit);
      return;
    }
    if (!isObject(node)) return;
    for (const key of ['unidades', 'units', 'items', 'data']) {
      if (Array.isArray(node[key])) {
        node[key].forEach(visit);
        return;
      }
      if (isObject(node[key]) && key === 'data') {
        visit(node[key]);
        return;
      }
    }
    const unit = normalizeUnit(node);
    if (unit) list.push(unit);
  };
  visit(payload);
  const map = new Map();
  list.forEach((unit) => map.set(unit.id, unit));
  return Array.from(map.values());
}

function currentSource() {
  return 'real';
}

function resetQueueState() {
  state.queues = {
    status: 'idle',
    data: [],
    error: null,
    updatedAt: null,
    loading: false,
    source: null,
    errorNotified: false
  };
  state.units = {
    status: 'idle',
    data: [],
    error: null,
    updatedAt: null,
    loading: false,
    source: null,
    errorNotified: false
  };
  state.lastAttended = null;
  state.attendedOverrides = {};
}

async function loadQueues(options = {}) {
  if (state.queues.loading) return false;
  const silent = Boolean(options.silent);
  const source = 'real';
  state.queues.loading = true;
  state.queues.error = null;
  if (!state.queues.data.length && !silent) state.queues.status = 'loading';
  if (!silent && activeRoute.name === 'colas') repaint(renderColasView(), false);
  try {
    const payload = await apiRequest(endpointFor('colas'), { timeout: 20000 });
    const items = normalizeQueuePayload(payload);
    state.queues = {
      status: 'ready',
      data: items,
      error: null,
      updatedAt: Date.now(),
      loading: false,
      source,
      errorNotified: false
    };
    return true;
  } catch (error) {
    const message = readableError(error);
    state.queues.loading = false;
    state.queues.status = state.queues.data.length ? 'ready' : 'error';
    state.queues.error = message;
    state.queues.source = source;
    if (!state.queues.errorNotified) {
      state.queues.errorNotified = true;
      toast('error', 'No se pudieron cargar las colas', message);
    }
    return false;
  }
}

async function loadUnits(options = {}) {
  if (state.units.loading) return false;
  const source = 'real';
  state.units.loading = true;
  state.units.error = null;
  try {
    const payload = await apiRequest(endpointFor('unidades'), { timeout: 20000 });
    const items = normalizeUnitsPayload(payload);
    state.units = {
      status: 'ready',
      data: items,
      error: null,
      updatedAt: Date.now(),
      loading: false,
      source,
      errorNotified: false
    };
    return true;
  } catch (error) {
    const message = readableError(error);
    state.units.loading = false;
    state.units.status = state.units.data.length ? 'ready' : 'error';
    state.units.error = message;
    state.units.source = source;
    if (!state.units.errorNotified) {
      state.units.errorNotified = true;
      toast('warn', 'Unidades no disponibles', message);
    }
    return false;
  }
}

function queueNeedsLoad() {
  return state.queues.source !== currentSource() || state.queues.status === 'idle' || (!state.queues.loading && state.queues.status === 'error');
}

function unitNeedsLoad() {
  return state.units.source !== currentSource() || state.units.status === 'idle' || (!state.units.loading && state.units.status === 'error');
}

function isAttended(item, department) {
  if (!item || !department) return false;
  if (item.atenciones?.[department]) return true;
  return Boolean(state.attendedOverrides[`${item.id}|${department}`]);
}

function remainingDepartments(item) {
  return (item.departamentos || []).filter((department) => !isAttended(item, department));
}

function isActiveEmergency(item) {
  return remainingDepartments(item).length > 0;
}

function queueCounts() {
  const counts = { todas: 0, bomberos: 0, policia: 0, ambulancia: 0, defensa_civil: 0 };
  for (const item of state.queues.data) {
    if (!isActiveEmergency(item)) continue;
    counts.todas += 1;
    for (const department of Object.keys(DEPARTMENTS)) {
      if (item.departamentos.includes(department) && !isAttended(item, department)) counts[department] += 1;
    }
  }
  return counts;
}

/**
 * Filtra las colas para la vista.
 *
 * El filtro NUNCA reordena: la prioridad (severidad) ya viene resuelta por la cola con
 * prioridad del backend; aquí solo se descartan reportes por severidad, departamento o
 * texto, y se mantiene el orden recibido.
 *
 * @returns {Array<Object>} Reportes visibles en la tabla de colas.
 */
function filterQueueItems() {
  const departmentFilter = state.filters.queueDept;
  const severityFilter = state.filters.queueSeverity;
  const query = normalizeKey(state.filters.queueQuery);
  let items = state.queues.data.filter((item) => {
    if (departmentFilter === 'todas') return isActiveEmergency(item);
    return item.departamentos.includes(departmentFilter) && !isAttended(item, departmentFilter);
  });
  if (severityFilter !== 'todas') items = items.filter((item) => String(item.severidad) === severityFilter);
  if (query) {
    items = items.filter((item) => {
      const haystack = normalizeKey([
        item.id,
        item.texto,
        item.informe,
        item.unidad,
        ...(item.departamentos || []).map(departmentLabel)
      ].join(' '));
      return haystack.includes(query);
    });
  }
  return items.sort((left, right) => {
    const severityDifference = (left.severidad || 99) - (right.severidad || 99);
    if (severityDifference !== 0) return severityDifference;
    const leftTime = new Date(left.fecha).getTime() || 0;
    const rightTime = new Date(right.fecha).getTime() || 0;
    return leftTime - rightTime;
  });
}

function despachoBadges(item) {
  return (item.despachos || []).map((despacho) => {
    const segundos = Number(despacho.restante_seg);
    const eta = Number.isFinite(segundos) ? ` · ${Math.max(0, Math.ceil(segundos))} s` : '';
    const estado = despacho.estado === 'atendiendo' ? 'ATENDIENDO' : 'EN CAMINO';
    return `<span class="badge badge-info">${icon(despacho.estado === 'atendiendo' ? 'shield' : 'location')}${estado} · ${escapeHtml(despacho.unidad || '')}${eta}</span>`;
  }).join('');
}

function queueRowHtml(item, index) {
  const activeDepartments = remainingDepartments(item);
  const attendedDepartments = (item.departamentos || []).filter((department) => isAttended(item, department));
  const currentAttending = state.attending?.id === item.id;
  const confidence = typeof item.confianza === 'number' ? Math.round(item.confianza * 100) : null;
  const coordinates = Number.isFinite(item.lat)
    ? `${Number(item.lat).toFixed(4)}, ${Number(item.lng).toFixed(4)} · ${item.zona_nombre || 'Bogotá'}`
    : Number.isInteger(item.x) && Number.isInteger(item.y) ? `X ${item.x} · Y ${item.y}` : 'Sin ubicación';
  return `<article class="queue-row">
    <div class="queue-pos"><strong>${String(index + 1).padStart(2, '0')}</strong><span>PRIOR</span></div>
    <div class="queue-main">
      <div class="queue-top">
        ${severityTag(item.severidad)}
        ${(item.departamentos || []).map(deptChip).join('')}
        ${confidence !== null && confidence < 60 ? '<span class="badge badge-warn">REVISAR</span>' : ''}
        ${despachoBadges(item)}
      </div>
      <p class="queue-text"><span class="queue-id">${escapeHtml(item.id)}</span> · ${escapeHtml(truncate(item.texto || 'Sin descripción', 260))}</p>
      <div class="queue-meta">
        <span>${icon('clock')}${escapeHtml(timeAgo(item.fecha))}</span>
        <span>${icon('location')}${escapeHtml(coordinates)}</span>
        ${confidence !== null ? `<span>${icon('spark')}Confianza ${confidence}%</span>` : ''}
        ${item.unidad ? `<span>${icon('shield')}${escapeHtml(item.unidad)}</span>` : ''}
        ${activeDepartments.length ? `<span>${icon('send')}${escapeHtml(activeDepartments.map(departmentLabel).join(', '))}</span>` : ''}
      </div>
      ${attendedDepartments.length ? `<div class="chip-row">${attendedDepartments.map((department) => `<span class="badge badge-success">${escapeHtml(departmentShort(department))} ATENDIDA</span>`).join('')}</div>` : ''}
    </div>
    <div class="queue-side">
      <button type="button" class="btn btn-small btn-secondary" data-action="queue-open" data-id="${escapeHtml(item.id)}">${icon('right')}Detalle</button>
      <button type="button" class="btn btn-small btn-primary${currentAttending ? ' is-loading' : ''}" data-action="queue-attend" data-id="${escapeHtml(item.id)}" ${currentAttending ? 'disabled' : ''}>${icon('check')}${currentAttending ? 'Enviando…' : 'Atender'}</button>
    </div>
  </article>`;
}

function queueResultsHtml() {
  const items = filterQueueItems();
  if (!items.length) {
    const hasFilters = state.filters.queueDept !== 'todas' || state.filters.queueSeverity !== 'todas' || Boolean(state.filters.queueQuery);
    return {
      count: 0,
      html: `<div class="empty-inline">No hay emergencias que coincidan con los filtros actuales.${hasFilters ? ' <button type="button" class="btn btn-small btn-ghost" data-action="queue-clear-filters">Limpiar filtros</button>' : ''}</div>`
    };
  }
  return {
    count: items.length,
    html: items.map((item, index) => queueRowHtml(item, index)).join('')
  };
}

function updateQueueResults() {
  const results = queueResultsHtml();
  const container = document.getElementById('queue-results');
  const count = document.getElementById('queue-result-count');
  if (container) container.innerHTML = results.html;
  if (count) count.textContent = `${results.count} ${results.count === 1 ? 'emergencia activa' : 'emergencias activas'}`;
}

function renderQueueTabs(counts) {
  const departments = [['todas', 'TODAS'], ...Object.entries(DEPARTMENTS).map(([key, value]) => [key, value.label])];
  return `<div class="queue-tabs" role="group" aria-label="Filtrar por departamento">
    ${departments.map(([key, label]) => `<button type="button" class="queue-tab" data-action="queue-dept" data-dept="${key}" aria-pressed="${state.filters.queueDept === key}">${escapeHtml(label.toUpperCase())} ${counts[key] ?? counts.todas}</button>`).join('')}
  </div>`;
}

function renderColasView() {
  const loading = !state.queues.data.length && (state.queues.status === 'loading' || state.queues.status === 'idle' || state.queues.loading);
  const failed = !state.queues.data.length && state.queues.status === 'error';
  const header = `<div class="page-head">
    <div class="page-head-main">
      <span class="eyebrow">Operaciones · Colas por prioridad</span>
      <h1 class="page-title">COLAS DE <span class="accent">ATENCIÓN</span></h1>
      <p class="lead">Cada departamento atiende su propia cola. Marcar una emergencia como atendida en un servicio no la elimina de los demás.</p>
    </div>
    <div class="page-head-actions">
      <button type="button" class="btn btn-secondary" data-action="refresh-queues" ${state.queues.loading ? 'disabled' : ''}>${icon('refresh')}${state.queues.loading ? 'Actualizando…' : 'Actualizar'}</button>
      <a class="btn btn-primary" href="#/ingreso">${icon('plus')}Nuevo reporte</a>
    </div>
  </div>`;
  if (failed) {
    return `<section aria-labelledby="queues-title">${header}
      <div class="state-panel is-error">
        ${icon('alert')}
        <h2>NO SE PUDIERON CARGAR LAS COLAS</h2>
        <p>${escapeHtml(state.queues.error || 'El backend no devolvió datos.')}</p>
        <div class="state-actions">
          <button type="button" class="btn btn-primary" data-action="refresh-queues">${icon('refresh')}Reintentar</button>
          <a class="btn btn-secondary" href="#/config">${icon('gear')}Configurar API</a>
        </div>
      </div>
    </section>`;
  }
  if (loading) {
    return `<section aria-labelledby="queues-title">${header}
      <div class="loading-state" aria-label="Cargando colas">
        <div class="skeleton-row"></div>
        <div class="skeleton-row"></div>
        <div class="skeleton-row"></div>
      </div>
      <div class="loading-line" style="margin-top:18px"><span class="spinner" aria-hidden="true"></span><span>Consultando colas del backend…</span></div>
    </section>`;
  }
  const counts = queueCounts();
  const results = queueResultsHtml();
  const deptCards = Object.entries(DEPARTMENTS).map(([key, department]) => `<div class="dept-card">
      <div class="dept-card-top">
        <span class="dept-card-name">${icon(department.icon)}${escapeHtml(department.label)}</span>
        <span class="dept-count">${String(counts[key]).padStart(2, '0')}</span>
      </div>
      <button type="button" class="btn btn-small btn-secondary" data-action="queue-dept" data-dept="${key}">Abrir cola</button>
    </div>`).join('');
  const warning = state.queues.error
    ? `<div class="status-detail is-warn"><strong>Actualización fallida</strong><p>${escapeHtml(state.queues.error)} Se muestran los últimos datos recibidos.</p></div>`
    : '';
  const lastAttended = state.lastAttended
    ? `<div class="last-attended" role="status">
        ${icon('check')}
        <p><strong>${escapeHtml(departmentLabel(state.lastAttended.department))}</strong> marcó ${escapeHtml(state.lastAttended.id)} como atendida. ${state.lastAttended.remaining > 0 ? `La emergencia permanece en ${state.lastAttended.remaining} ${state.lastAttended.remaining === 1 ? 'cola activa' : 'colas activas'}.` : 'Todas sus colas quedaron cerradas.'}</p>
        <button type="button" class="btn btn-small btn-ghost" data-action="queue-all">Ver todas</button>
      </div>`
    : '';
  return `<section aria-labelledby="queues-title">
    ${header}
    <div class="od-row" style="justify-content:space-between;margin-bottom:16px;flex-wrap:wrap">
      <span class="live-tag ${state.queues.error ? 'is-warn' : 'is-live'}">${state.queues.updatedAt ? `Actualizado ${escapeHtml(timeAgo(state.queues.updatedAt))}` : 'Sin sincronizar'}</span>
      <span class="badge badge-info">API REAL</span>
    </div>
    ${warning}
    <div class="queue-counts">${deptCards}</div>
    ${lastAttended}
    <div class="filter-bar">
      <label class="field od-fill">
        <span class="field-label">Buscar</span>
        <input class="input" type="search" data-field="queue-search" value="${escapeHtml(state.filters.queueQuery)}" placeholder="ID, texto o unidad" autocomplete="off">
      </label>
      <label class="field">
        <span class="field-label">Severidad</span>
        <select class="select" data-filter="queue-severity">
          <option value="todas"${state.filters.queueSeverity === 'todas' ? ' selected' : ''}>Todas</option>
          ${[1, 2, 3, 4, 5].map((severity) => `<option value="${severity}"${state.filters.queueSeverity === String(severity) ? ' selected' : ''}>${severity} · ${escapeHtml(SEVERITIES[severity].label)}</option>`).join('')}
        </select>
      </label>
      <div class="od-fill"></div>
      <span id="queue-result-count" class="muted small">${results.count} ${results.count === 1 ? 'emergencia activa' : 'emergencias activas'}</span>
    </div>
    ${renderQueueTabs(counts)}
    <div id="queue-results" class="queue-list">${results.html}</div>
  </section>`;
}

async function routeQueues(token) {
  document.title = 'Colas // SGE';
  if (queueNeedsLoad()) {
    showView(renderColasView(), true);
    await loadQueues();
    if (token !== routeToken) return;
    repaint(renderColasView(), false);
  } else {
    showView(renderColasView(), true);
  }
  startPolling(async () => {
    await loadQueues({ silent: true });
    if (token === routeToken && activeRoute.name === 'colas') repaint(renderColasView(), false);
  }, state.config.refreshSec * 1000);
}

function filteredMapEmergencyItems() {
  const department = state.filters.mapDept;
  const severity = state.filters.mapSeverity;
  return state.queues.data.filter((item) => {
    if (department !== 'todas') {
      if (!item.departamentos.includes(department) || isAttended(item, department)) return false;
    } else if (!isActiveEmergency(item)) {
      return false;
    }
    if (severity !== 'todas' && String(item.severidad) !== severity) return false;
    return true;
  }).sort((left, right) => (left.severidad || 99) - (right.severidad || 99));
}

function filteredMapUnits() {
  const department = state.filters.mapDept;
  return state.units.data.filter((unit) => department === 'todas' || unit.departamento === department);
}

function zoneForName(name) {
  const key = normalizeKey(name);
  return (state.mapData.data?.zonas || []).find((zone) => normalizeKey(zone.nombre) === key || normalizeKey(zone.id) === key) || null;
}

function ensureLocalities() {
  if (localitiesGeoJson) return Promise.resolve(localitiesGeoJson);
  if (localitiesPromise) return localitiesPromise;
  localitiesPromise = fetch('data/bogota-localidades.geojson', { cache: 'force-cache' })
    .then((response) => (response.ok ? response.json() : null))
    .then((data) => {
      localitiesGeoJson = data;
      if (intakeMap) initIntakeMap();
      if (tacticalMap) drawMapBaseLayers();
      return data;
    })
    .catch(() => null);
  return localitiesPromise;
}

async function loadMapData(options = {}) {
  if (state.mapData.loading) return false;
  const silent = Boolean(options.silent);
  state.mapData.loading = true;
  state.mapData.error = null;
  if (!silent) state.mapData.status = 'loading';
  try {
    const payload = await apiRequest(endpointFor('mapa'), { timeout: 45000 });
    state.mapData = {
      status: 'ready',
      data: payload,
      error: null,
      updatedAt: Date.now(),
      loading: false
    };
    if (tacticalMap) drawMapBaseLayers();
    return true;
  } catch (error) {
    state.mapData = {
      status: state.mapData.data ? 'ready' : 'error',
      data: state.mapData.data,
      error: readableError(error),
      updatedAt: state.mapData.updatedAt,
      loading: false
    };
    if (!silent) toast('error', 'No se pudo cargar el mapa', state.mapData.error);
    return false;
  }
}

async function loadSimulationState(options = {}) {
  try {
    const payload = await apiRequest(endpointFor('simulacionEstado'), { timeout: 15000 });
    state.simulation = {
      status: 'ready',
      data: payload,
      error: null,
      loading: Boolean(options.loading),
      interval: payload?.intervalo_seg || state.simulation.interval
    };
    return true;
  } catch (error) {
    state.simulation = {
      ...state.simulation,
      status: state.simulation.data ? 'ready' : 'error',
      error: readableError(error),
      loading: false
    };
    return false;
  }
}

async function loadAutomationState(options = {}) {
  try {
    const payload = await apiRequest(endpointFor('automatizacionEstado'), { timeout: 15000 });
    state.automation = {
      status: 'ready',
      data: payload,
      error: null,
      loading: false
    };
    return true;
  } catch (error) {
    state.automation = {
      ...state.automation,
      status: state.automation.data ? 'ready' : 'error',
      error: readableError(error),
      loading: false
    };
    return false;
  }
}

function tileLayer() {
  return L.tileLayer('https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png', {
    maxZoom: 19,
    attribution: '&copy; OpenStreetMap · Localidades y ejes viales: Datos Abiertos Bogot?'
  });
}

function emergencyIcon(item) {
  const short = item.departamentos.length > 1 ? 'MULTI' : departmentShort(item.departamentos[0]);
  return L.divIcon({
    className: 'sge-map-icon',
    html: `<div class="map-marker sev-${item.severidad || 5}${item.simulada ? ' is-simulated' : ''}"><span class="marker-sev">${item.severidad || '?'}</span><span class="marker-dept">${escapeHtml(short)}</span></div>`,
    iconSize: [30, 30],
    iconAnchor: [15, 15],
    popupAnchor: [0, -14]
  });
}

function unitIcon(unit) {
  const actividad = unit.actividad || (unit.disponible ? 'disponible' : 'en_camino');
  return L.divIcon({
    className: `sge-map-icon unit-live unit-${actividad}`,
    html: `<div class="unit-marker${unit.disponible ? '' : ' is-busy'} is-${actividad}" title="${escapeHtml(unit.nombre)}">${escapeHtml(unit.id.slice(0, 6))}${actividad === 'en_camino' ? '<span class="unit-pulse"></span>' : ''}</div>`,
    iconSize: [30, 20],
    iconAnchor: [15, 10],
    popupAnchor: [0, -10]
  });
}

function emergencyPopup(item) {
  const zone = item.zona_nombre || (item.zona ? item.zona.replace(/_/g, ' ') : 'Sin zona');
  const route = item.ruta?.distancia_km ? `<br><span class="mono">${Number(item.ruta.distancia_km).toFixed(2)} km · ETA ${Number(item.eta_min || 0).toFixed(0)} min</span>` : '';
  return `<div class="map-popup">
    <strong>${escapeHtml(item.id)}</strong>
    <span>${escapeHtml(truncate(item.texto || 'Sin descripción', 150))}</span>
    <span>${escapeHtml(zone)} · SEV ${item.severidad || '?'}${item.simulada ? ' · simulación' : ''}</span>
    ${route}
    <a href="#/detalle/${encodeURIComponent(item.id)}">Abrir detalle</a>
  </div>`;
}

function unitPopup(unit) {
  const actividad = unit.actividad === 'atendiendo'
    ? 'ATENDIENDO'
    : unit.actividad === 'en_camino' ? `EN CAMINO${Number.isFinite(unit.restante_seg) ? ` · ${Math.ceil(unit.restante_seg)} s` : ''}` : 'DISPONIBLE';
  return `<div class="map-popup">
    <strong>${escapeHtml(unit.nombre)}</strong>
    <span>${escapeHtml(departmentLabel(unit.departamento))} · ${escapeHtml(unit.estado)}</span>
    <span>${actividad}${unit.emergencia_id ? ` · ${escapeHtml(unit.emergencia_id)}` : ''}</span>
    <span>${escapeHtml(unit.zona_nombre || 'Sin zona')} · ${unit.lat !== null ? `${Number(unit.lat).toFixed(4)}, ${Number(unit.lng).toFixed(4)}` : 'Sin GPS'}</span>
  </div>`;
}

function drawMapBaseLayers() {
  if (!tacticalMap || !tacticalLayers) return;
  tacticalLayers.roads.clearLayers();
  tacticalLayers.zones.clearLayers();
  const data = state.mapData.data;
  if (!data) return;
  const nodes = data.nodos || [];
  for (const edge of data.aristas || []) {
    const a = nodes[edge.a];
    const b = nodes[edge.b];
    if (!a || !b) continue;
    L.polyline([[a.lat, a.lng], [b.lat, b.lng]], {
      color: edge.enlace ? '#3a2f22' : '#24303c',
      weight: edge.enlace ? 1 : 1.2,
      opacity: 0.65,
      interactive: false
    }).addTo(tacticalLayers.roads);
  }
  if (localitiesGeoJson) {
    L.geoJSON(localitiesGeoJson, {
      style: (feature) => {
        const zone = zoneForName(feature.properties?.nombre);
        const color = DEPT_COLORS[zone?.departamentos?.[0]] || DEPT_COLORS.sin_asignar;
        return { color, weight: 1.2, opacity: 0.5, fillColor: color, fillOpacity: 0.06 };
      },
      onEachFeature: (feature, layer) => {
        const zone = zoneForName(feature.properties?.nombre);
        layer.bindTooltip(`${feature.properties?.nombre || 'Localidad'}${zone?.departamentos?.length ? ` ? ${zone.departamentos.map(departmentLabel).join(', ')}` : ''}`, { sticky: true });
      }
    }).addTo(tacticalLayers.zones);
  } else {
    for (const zone of data.zonas || []) {
      const color = DEPT_COLORS[zone.departamentos?.[0]] || DEPT_COLORS.sin_asignar;
      L.polygon((zone.poligono || []).map(([lat, lng]) => [lat, lng]), {
        color, weight: 1.2, opacity: 0.5, fillColor: color, fillOpacity: 0.06
      }).bindTooltip(`${zone.nombre} · ${zone.departamentos.map(departmentLabel).join(', ')}`).addTo(tacticalLayers.zones);
    }
  }
}

function ensureTacticalMap() {
  const container = document.getElementById('tactical-map');
  if (!container) return;
  if (!window.L) {
    container.innerHTML = '<div class="map-fallback">Leaflet no está disponible. Revisa vendor/leaflet/leaflet.js.</div>';
    return;
  }
  if (tacticalMap) {
    tacticalMap.remove();
    tacticalMap = null;
    tacticalLayers = null;
    tacticalUnitMarkers.clear();
    tacticalUnitRoutes.clear();
  }
  tacticalMap = L.map(container, {
    center: BOGOTA_CENTER,
    zoom: BOGOTA_ZOOM,
    zoomControl: true,
    attributionControl: true
  });
  tileLayer().addTo(tacticalMap);
  tacticalLayers = {
    roads: L.layerGroup().addTo(tacticalMap),
    zones: L.layerGroup().addTo(tacticalMap),
    routes: L.layerGroup().addTo(tacticalMap),
    unitRoutes: L.layerGroup().addTo(tacticalMap),
    units: L.layerGroup().addTo(tacticalMap),
    emergencies: L.layerGroup().addTo(tacticalMap)
  };
  if (state.mapData.data?.bbox) {
    const { norte, sur, oeste, este } = state.mapData.data.bbox;
    tacticalMap.fitBounds([[sur, oeste], [norte, este]], { padding: [16, 16] });
  }
  drawMapBaseLayers();
  refreshTacticalLayers();
  setTimeout(() => tacticalMap && tacticalMap.invalidateSize(), 120);
}

function refreshTacticalLayers() {
  if (!tacticalMap || !tacticalLayers) return;
  tacticalLayers.emergencies.clearLayers();
  tacticalLayers.routes.clearLayers();
  const items = filteredMapEmergencyItems().filter((item) => Number.isFinite(item.lat) && Number.isFinite(item.lng));
  for (const item of items) {
    L.marker([item.lat, item.lng], { icon: emergencyIcon(item), title: `${item.id} · SEV ${item.severidad}` })
      .bindPopup(emergencyPopup(item))
      .addTo(tacticalLayers.emergencies);
    if (item.ruta?.puntos?.length > 1) {
      L.polyline(item.ruta.puntos.map(([lat, lng]) => [lat, lng]), {
        color: item.severidad === 1 ? '#ff6b77' : '#e8c15b',
        weight: 2.5,
        opacity: 0.85,
        dashArray: '7 5',
        interactive: false
      }).addTo(tacticalLayers.routes);
    }
  }
  const visibles = new Set();
  for (const unit of filteredMapUnits().filter((unit) => Number.isFinite(unit.lat) && Number.isFinite(unit.lng))) {
    visibles.add(unit.id);
    const existente = tacticalUnitMarkers.get(unit.id);
    if (existente) {
      existente.setLatLng([unit.lat, unit.lng]);
      existente.setIcon(unitIcon(unit));
      existente.setPopupContent(unitPopup(unit));
    } else {
      const marker = L.marker([unit.lat, unit.lng], { icon: unitIcon(unit), title: unit.nombre })
        .bindPopup(unitPopup(unit))
        .addTo(tacticalLayers.units);
      marker.unitId = unit.id;
      tacticalUnitMarkers.set(unit.id, marker);
    }
  }
  for (const [id, marker] of tacticalUnitMarkers) {
    if (!visibles.has(id)) {
      tacticalLayers.units.removeLayer(marker);
      tacticalUnitMarkers.delete(id);
    }
  }

  const rutasVisibles = new Set();
  for (const unit of filteredMapUnits()) {
    const puntos = unit.ruta?.puntos;
    let latlngs = Array.isArray(puntos) && puntos.length >= 2
      ? puntos.map(([lat, lng]) => [lat, lng])
      : null;
    if (!latlngs && Number.isFinite(unit.lat) && Number.isFinite(unit.lng) && unit.emergencia_id) {
      const destino = state.queues.data.find((item) => item.id === unit.emergencia_id);
      if (destino && Number.isFinite(destino.lat) && Number.isFinite(destino.lng)) {
        latlngs = [[unit.lat, unit.lng], [destino.lat, destino.lng]];
      }
    }
    if (!latlngs) continue;
    const color = DEPT_COLORS[unit.departamento] || '#d4af37';
    const existente = tacticalUnitRoutes.get(unit.id);
    if (existente) {
      existente.halo.setLatLngs(latlngs);
      existente.line.setLatLngs(latlngs);
      existente.line.setStyle({ color });
      existente.halo.setStyle({ color });
      existente.end.setLatLng(latlngs[latlngs.length - 1]);
      existente.end.setStyle({ color });
    } else {
      const halo = L.polyline(latlngs, {
        color,
        weight: 14,
        opacity: 0.16,
        lineCap: 'round',
        interactive: false
      }).addTo(tacticalLayers.unitRoutes);
      const line = L.polyline(latlngs, {
        color,
        weight: 4,
        opacity: 0.95,
        lineCap: 'round',
        dashArray: '12 10',
        className: 'unit-route',
        interactive: false
      }).addTo(tacticalLayers.unitRoutes);
      const end = L.circleMarker(latlngs[latlngs.length - 1], {
        radius: 7,
        color,
        weight: 2,
        fillColor: color,
        fillOpacity: 0.18,
        className: 'unit-route-end',
        interactive: false
      }).addTo(tacticalLayers.unitRoutes);
      tacticalUnitRoutes.set(unit.id, { halo, line, end });
    }
    rutasVisibles.add(unit.id);
  }
  for (const [id, entry] of tacticalUnitRoutes) {
    if (!rutasVisibles.has(id)) {
      tacticalLayers.unitRoutes.removeLayer(entry.halo);
      tacticalLayers.unitRoutes.removeLayer(entry.line);
      tacticalLayers.unitRoutes.removeLayer(entry.end);
      tacticalUnitRoutes.delete(id);
    }
  }

  const counter = document.getElementById('map-counts');
  if (counter) counter.textContent = `${items.length} emergencias · ${filteredMapUnits().filter((u) => Number.isFinite(u.lat)).length} unidades`;
  const tag = document.getElementById('map-updated');
  if (tag) tag.textContent = state.queues.updatedAt ? `ACT. ${timeAgo(state.queues.updatedAt)}` : 'SIN SYNC';
}

function unitRowHtml(unit) {
  const estado = unit.actividad === 'atendiendo'
    ? `ATENDIENDO${Number.isFinite(unit.restante_seg) ? ` · ${Math.ceil(unit.restante_seg)} s` : ''}`
    : unit.actividad === 'en_camino'
      ? `EN CAMINO${Number.isFinite(unit.restante_seg) ? ` · ${Math.ceil(unit.restante_seg)} s` : ''}`
      : unit.disponible ? 'DISPONIBLE' : 'EN SERVICIO';
  const badge = unit.actividad === 'en_camino' || unit.actividad === 'atendiendo' ? 'badge-warn' : unit.disponible ? 'badge-success' : 'badge-muted';
  return `<div class="unit-row">
    <div><strong>${escapeHtml(unit.nombre)}</strong><span>${escapeHtml(departmentLabel(unit.departamento))} · ${escapeHtml(unit.zona_nombre || 'Sin zona')}${unit.emergencia_id ? ` · ${escapeHtml(unit.emergencia_id)}` : ''}</span></div>
    <span class="badge ${badge}">${escapeHtml(estado)}</span>
  </div>`;
}

function updateMapSide() {
  const list = document.getElementById('map-units-list');
  if (list) {
    list.innerHTML = state.units.data.length
      ? state.units.data.map(unitRowHtml).join('')
      : `<div class="empty-inline">${state.units.loading ? 'Cargando unidades?' : state.units.error ? 'No se pudieron cargar las unidades.' : 'No hay unidades informadas.'}</div>`;
  }
  const status = document.getElementById('sim-status');
  if (status) {
    const sim = state.simulation.data;
    status.innerHTML = sim
      ? `<strong class="${sim.activa ? 'text-ok' : 'text-muted'}">${sim.activa ? 'SIMULANDO' : 'DETENIDA'}</strong> · ${sim.generadas || 0} generadas · ${sim.emergencias || 0} en sistema · ${sim.zonas || 0} zonas`
      : 'Sin datos de simulación.';
  }
  const autoStatus = document.getElementById('auto-status');
  if (autoStatus) {
    const auto = state.automation.data;
    autoStatus.innerHTML = auto
      ? `<strong class="${auto.activa ? 'text-ok' : 'text-muted'}">${auto.activa ? 'AUTOMÁTICO' : 'MANUAL'}</strong> · ${auto.despachos_activos || 0} en curso · ${auto.en_camino || 0} en camino · ${auto.atendiendo || 0} atendiendo · ${auto.resueltas || 0} resueltas`
      : 'Sin datos de automatización.';
  }
  const audit = document.getElementById('map-audit-note');
  if (audit) {
    audit.textContent = 'Auditoría en PostgreSQL · trazabilidad completa';
  }
  refreshTacticalLayers();
}

function renderMapView() {
  const items = filteredMapEmergencyItems();
  const located = items.filter((item) => Number.isFinite(item.lat) && Number.isFinite(item.lng));
  const units = filteredMapUnits();
  const zones = state.mapData.data?.zonas || [];
  const warning = state.mapData.error
    ? `<div class="status-detail is-warn"><strong>Mapa no disponible</strong><p>${escapeHtml(state.mapData.error)}</p></div>`
    : state.queues.error
      ? `<div class="status-detail is-warn"><strong>Colas desactualizadas</strong><p>${escapeHtml(state.queues.error)}</p></div>`
      : '';
  const zoneRows = zones.length
    ? zones.map((zone) => `<div class="zone-row"><span class="legend-block" style="background:${DEPT_COLORS[zone.departamentos?.[0]] || DEPT_COLORS.sin_asignar}"></span><div><strong>${escapeHtml(zone.nombre)}</strong><span>${zone.departamentos.map(departmentLabel).join(' ? ')}</span></div><span class="mono">${(items.filter((item) => item.zona === zone.id).length)}</span></div>`).join('')
    : '<div class="empty-inline">Cargando localidades?</div>';
  const sim = state.simulation.data;
  const auto = state.automation.data;
  return `<section aria-labelledby="map-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Geolocalización táctica · Bogotá D.C.</span>
        <h1 id="map-title" class="page-title">MAPA <span class="accent">REAL</span></h1>
        <p class="lead">Localidades reales, red vial arterial y rutas calculadas con Dijkstra. Los departamentos operan en zonas asignadas de la ciudad.</p>
      </div>
      <div class="page-head-actions">
        <button type="button" class="btn btn-secondary" data-action="refresh-map" ${state.queues.loading ? 'disabled' : ''}>${icon('refresh')}${state.queues.loading ? 'Actualizando?' : 'Actualizar'}</button>
        <a class="btn btn-primary" href="#/ingreso">${icon('plus')}Nuevo reporte</a>
      </div>
    </div>
    ${warning}
    <div class="map-layout">
      <section class="panel map-panel" aria-labelledby="tactical-map-title">
        <div class="map-toolbar">
          <div>
            <h2 id="tactical-map-title" class="panel-title">${icon('map')}Bogotá operativa</h2>
            <span class="panel-kicker" id="map-counts">${located.length} emergencias · ${units.length} unidades</span>
          </div>
          <span class="live-tag ${state.queues.error ? 'is-warn' : 'is-live'}" id="map-updated">${state.queues.updatedAt ? `ACT. ${escapeHtml(timeAgo(state.queues.updatedAt))}` : 'SIN SYNC'}</span>
        </div>
        <div id="tactical-map" class="tactical-map" role="application" aria-label="Mapa de Bogot? con emergencias, unidades y rutas"></div>
        <div class="map-legend">
          ${Object.entries(DEPARTMENTS).map(([key, dept]) => `<span class="legend-item"><span class="legend-block" style="background:${DEPT_COLORS[key]}"></span>${escapeHtml(dept.label)}</span>`).join('')}
          <span class="legend-item"><span class="legend-block unit"></span>UNIDAD</span>
          <span class="legend-item"><span class="legend-route"></span>RUTA DE UNIDAD</span>
        </div>
        <p class="map-mode-note">Localidades y ejes viales reales de Datos Abiertos Bogot?. Las teselas de OpenStreetMap son opcionales: sin internet el mapa sigue mostrando zonas, vías y marcadores.</p>
      </section>
      <aside class="map-side">
        <section class="panel">
          <div class="panel-head">
            <div><h2 class="panel-title">${icon('queues')}Filtros</h2><span class="panel-kicker">Vista del tablero</span></div>
          </div>
          <label class="field">
            <span class="field-label">Severidad</span>
            <select class="select" data-filter="map-severity">
              <option value="todas"${state.filters.mapSeverity === 'todas' ? ' selected' : ''}>Todas</option>
              ${[1, 2, 3, 4, 5].map((severity) => `<option value="${severity}"${state.filters.mapSeverity === String(severity) ? ' selected' : ''}>${severity} · ${escapeHtml(SEVERITIES[severity].label)}</option>`).join('')}
            </select>
          </label>
          <label class="field">
            <span class="field-label">Departamento</span>
            <select class="select" data-filter="map-dept">
              <option value="todas"${state.filters.mapDept === 'todas' ? ' selected' : ''}>Todos</option>
              ${Object.entries(DEPARTMENTS).map(([key, department]) => `<option value="${key}"${state.filters.mapDept === key ? ' selected' : ''}>${escapeHtml(department.label)}</option>`).join('')}
            </select>
          </label>
          <p class="map-mode-note">Los filtros no alteran las colas reales; solo la vista del mapa.</p>
        </section>
        <section class="panel simulation-panel">
          <div class="panel-head">
            <div><h2 class="panel-title">${icon('spark')}Simulación</h2><span class="panel-kicker">Emergencias al azar</span></div>
            <span class="live-tag ${sim?.activa ? 'is-live' : 'is-warn'}">${sim?.activa ? 'ACTIVA' : 'DETENIDA'}</span>
          </div>
          <div class="sim-status" id="sim-status">${sim ? `<strong class="${sim.activa ? 'text-ok' : 'text-muted'}">${sim.activa ? 'SIMULANDO' : 'DETENIDA'}</strong> · ${sim.generadas || 0} generadas · ${sim.emergencias || 0} en sistema · ${sim.zonas || 0} zonas` : 'Sin datos de simulación.'}</div>
          <div class="form-grid">
            <label class="field"><span class="field-label">Intervalo (s)</span><input id="sim-interval" class="input" type="number" min="5" max="3600" step="5" value="${escapeHtml(sim?.intervalo_seg || 15)}" data-field="sim-interval"></label>
            <label class="field"><span class="field-label">Cantidad</span><input id="sim-count" class="input" type="number" min="1" max="100" step="1" value="1" data-field="sim-count"></label>
          </div>
          <div class="sim-actions">
            <button type="button" class="btn btn-small btn-primary" data-action="sim-start">${icon('play')}Iniciar</button>
            <button type="button" class="btn btn-small btn-secondary" data-action="sim-stop">${icon('stop')}Detener</button>
            <button type="button" class="btn btn-small btn-secondary" data-action="sim-step">${icon('spark')}Generar</button>
          </div>
          <div class="sim-actions">
            <button type="button" class="btn btn-small btn-ghost" data-action="fleet-regenerate">${icon('refresh')}Regenerar flota</button>
            <button type="button" class="btn btn-small btn-danger-outline" data-action="op-init">${icon('shield')}Reiniciar todo</button>
          </div>
          <p class="map-mode-note" id="map-audit-note">Auditoría en PostgreSQL · trazabilidad completa</p>
        </section>
        <section class="panel automation-panel">
          <div class="panel-head">
            <div><h2 class="panel-title">${icon('shield')}Auto-despacho</h2><span class="panel-kicker">Asigna y resuelve</span></div>
            <span class="live-tag ${auto?.activa ? 'is-live' : 'is-warn'}">${auto?.activa ? 'ACTIVO' : 'DETENIDO'}</span>
          </div>
          <div class="sim-status" id="auto-status">${auto ? `<strong class="${auto.activa ? 'text-ok' : 'text-muted'}">${auto.activa ? 'AUTOMÁTICO' : 'MANUAL'}</strong> · ${auto.despachos_activos || 0} en curso · ${auto.en_camino || 0} en camino · ${auto.atendiendo || 0} atendiendo · ${auto.resueltas || 0} resueltas` : 'Sin datos de automatización.'}</div>
          <div class="form-grid">
            <label class="field"><span class="field-label">Minutos / segundo</span><input id="auto-speed" class="input" type="number" min="0.1" max="60" step="0.1" value="${escapeHtml(auto?.minutos_por_segundo || 1)}" data-field="auto-speed"></label>
          </div>
          <div class="sim-actions">
            <button type="button" class="btn btn-small btn-primary" data-action="auto-start">${icon('play')}Activar</button>
            <button type="button" class="btn btn-small btn-secondary" data-action="auto-stop">${icon('stop')}Pausar</button>
            <button type="button" class="btn btn-small btn-secondary" data-action="auto-step">${icon('spark')}Avanzar 1 min</button>
          </div>
          <p class="map-mode-note">El motor toma la emergencia más grave, le asigna la unidad con menor ETA y la resuelve al terminar la ruta y la atención.</p>
        </section>
        <section class="panel">
          <div class="panel-head">
            <div><h2 class="panel-title">${icon('shield')}Unidades</h2><span class="panel-kicker">${units.length} en vista</span></div>
          </div>
          <div class="units-list" id="map-units-list">${units.length ? units.map(unitRowHtml).join('') : `<div class="empty-inline">${state.units.loading ? 'Cargando unidades?' : state.units.error ? 'No se pudieron cargar las unidades.' : 'No hay unidades informadas.'}</div>`}</div>
        </section>
        <section class="panel">
          <div class="panel-head"><div><h2 class="panel-title">${icon('location')}Zonas</h2><span class="panel-kicker">${zones.length} localidades</span></div></div>
          <div class="zone-list">${zoneRows}</div>
        </section>
      </aside>
    </div>
  </section>`;
}

async function routeMap(token) {
  document.title = 'Mapa // SGE';
  showView(renderMapView(), true);
  await Promise.all([
    state.mapData.status === 'idle' ? loadMapData({ silent: true }) : Promise.resolve(true),
    queueNeedsLoad() ? loadQueues({ silent: Boolean(state.queues.data.length) }) : Promise.resolve(true),
    unitNeedsLoad() ? loadUnits({ silent: Boolean(state.units.data.length) }) : Promise.resolve(true),
    loadSimulationState(),
    loadAutomationState()
  ]);
  if (token !== routeToken) return;
  showView(renderMapView(), false);
  ensureTacticalMap();
  ensureLocalities();
  updateMapSide();
  const intervaloMapa = state.automation.data?.activa ? 2000 : state.config.refreshSec * 1000;
  startPolling(async () => {
    await Promise.all([loadQueues({ silent: true }), loadUnits({ silent: true }), loadSimulationState(), loadAutomationState()]);
    if (token === routeToken && activeRoute.name === 'mapa') updateMapSide();
  }, intervaloMapa);
}

function openUnitDialog(unit) {
  if (!unit) return;
  const coordinates = Number.isFinite(unit.lat)
    ? `${Number(unit.lat).toFixed(5)}, ${Number(unit.lng).toFixed(5)}`
    : Number.isInteger(unit.x) ? `X ${unit.x} · Y ${unit.y}` : 'Sin ubicación';
  openDialog({
    title: unit.nombre,
    body: `<div class="about-list">
      <div class="about-row"><span>Identificador</span><strong>${escapeHtml(unit.id)}</strong></div>
      <div class="about-row"><span>Departamento</span><strong>${escapeHtml(departmentLabel(unit.departamento))}</strong></div>
      <div class="about-row"><span>Estado</span><strong>${escapeHtml(unit.estado)}</strong></div>
      <div class="about-row"><span>Zona</span><strong>${escapeHtml(unit.zona_nombre || 'Sin zona')}</strong></div>
      <div class="about-row"><span>Coordenadas</span><strong>${escapeHtml(coordinates)}</strong></div>
    </div>`,
    confirmLabel: 'Cerrar',
    cancelLabel: null
  });
}

function findQueueItem(id) {
  return state.queues.data.find((item) => item.id === id) || null;
}

function detailLoadingView(id) {
  return `<section aria-labelledby="detail-loading-title">
    <div class="page-head">
      <div class="page-head-main">
        <a class="back-link" href="#/colas">${icon('left')}Volver a colas</a>
        <span class="eyebrow">Detalle de emergencia</span>
        <h1 id="detail-loading-title" class="page-title">CARGANDO <span class="accent">DETALLE</span></h1>
      </div>
    </div>
    <div class="state-panel"><span class="spinner" aria-hidden="true"></span><h2>RECUPERANDO ${escapeHtml(id)}</h2><p>Consultando la cola operativa.</p></div>
  </section>`;
}

function renderDetailView(item) {
  const remaining = remainingDepartments(item);
  const attended = (item.departamentos || []).filter((department) => isAttended(item, department));
  const confidence = typeof item.confianza === 'number' ? Math.round(item.confianza * 100) : null;
  const coordinates = Number.isFinite(item.lat) && Number.isFinite(item.lng)
    ? { lat: item.lat, lng: item.lng }
    : Number.isInteger(item.x) && Number.isInteger(item.y) ? { x: item.x, y: item.y } : null;
  const currentAttending = state.attending?.id === item.id;
  const queueMembership = (item.departamentos || []).map((department) => `<div class="detail-queue-item">
      <div>${deptChip(department)}</div>
      ${isAttended(item, department)
        ? '<span class="badge badge-success">ATENDIDA</span>'
        : `<button type="button" class="btn btn-small btn-primary${currentAttending ? ' is-loading' : ''}" data-action="detail-attend" data-id="${escapeHtml(item.id)}" data-dept="${escapeHtml(department)}" ${currentAttending ? 'disabled' : ''}>${icon('check')}${currentAttending ? 'Enviando…' : 'Atender'}</button>`}
    </div>`).join('');
  const locationText = coordinates
    ? coordinates.lat !== undefined
      ? `${Number(coordinates.lat).toFixed(5)}, ${Number(coordinates.lng).toFixed(5)}`
      : `X ${coordinates.x} · Y ${coordinates.y}`
    : 'Sin ubicación';
  const location = coordinates
    ? `<div class="about-list">
        <div class="about-row"><span>Zona</span><strong>${escapeHtml(item.zona_nombre || item.zona || 'Sin zona')}</strong></div>
        <div class="about-row"><span>Departamento de zona</span><strong>${escapeHtml(item.departamento_zona ? departmentLabel(item.departamento_zona) : '—')}</strong></div>
        <div class="about-row"><span>Coordenadas</span><strong>${escapeHtml(locationText)}</strong></div>
        <div class="about-row"><span>Ruta</span><strong>${item.ruta?.distancia_km ? `${Number(item.ruta.distancia_km).toFixed(2)} km · ${Number(item.eta_min || 0).toFixed(0)} min` : 'Sin ruta'}</strong></div>
        <div class="about-row"><span>Origen</span><strong>${item.simulada ? 'Simulación' : escapeHtml(item.origen || 'panel')}</strong></div>
      </div>`
    : `<div class="empty-inline">Esta emergencia no tiene ubicación registrada.</div>`;
  return `<section aria-labelledby="detail-title">
    <div class="page-head">
      <div class="page-head-main">
        <a class="back-link" href="#/colas">${icon('left')}Volver a colas</a>
        <span class="eyebrow">Operaciones · Detalle</span>
        <h1 id="detail-title" class="page-title">EMERGENCIA <span class="accent">${escapeHtml(item.id)}</span></h1>
        <p class="lead">Consulta el reporte, las colas donde sigue activa y el estado de atención por departamento.</p>
      </div>
      <div class="page-head-actions">
        <button type="button" class="btn btn-secondary" data-action="refresh-detail" data-id="${escapeHtml(item.id)}" ${state.queues.loading ? 'disabled' : ''}>${icon('refresh')}Actualizar</button>
        ${coordinates ? '<a class="btn btn-primary" href="#/mapa">' + icon('map') + 'Ver mapa</a>' : ''}
      </div>
    </div>
    <div class="detail-grid">
      <div class="detail-main">
        <section class="panel">
          <div class="detail-hero">
            <div class="detail-hero-main">
              <span class="detail-id">${escapeHtml(item.id)}${item.reporte_id ? ` · ${escapeHtml(item.reporte_id)}` : ''}</span>
              <div class="chip-row">${severityTag(item.severidad)}${(item.departamentos || []).map(deptChip).join('')}${confidence !== null && confidence < 60 ? '<span class="badge badge-warn">REVISAR</span>' : ''}</div>
              <p class="detail-text">${escapeHtml(item.texto || 'Sin descripción')}</p>
            </div>
          </div>
          <dl class="detail-list">
            <div><dt>Severidad</dt><dd>${item.severidad || '—'} · ${escapeHtml(SEVERITIES[item.severidad]?.label || 'Sin nivel')}</dd></div>
            <div><dt>Confianza</dt><dd>${confidence === null ? 'No informada' : `${confidence}%`}</dd></div>
            <div><dt>Fecha</dt><dd>${escapeHtml(formatDate(item.fecha))}</dd></div>
            <div><dt>Origen</dt><dd>${escapeHtml(item.origen || 'texto')}</dd></div>
            <div><dt>Ubicación</dt><dd>${escapeHtml(locationText)}</dd></div>
            <div><dt>Zona</dt><dd>${escapeHtml(item.zona_nombre || item.zona || 'Sin zona')}</dd></div>
            <div><dt>Unidad</dt><dd>${escapeHtml(item.unidad || 'No asignada')}</dd></div>
            <div><dt>Colas activas</dt><dd>${remaining.length}</dd></div>
            <div><dt>Colas atendidas</dt><dd>${attended.length}</dd></div>
          </dl>
        </section>
        <section class="panel">
          <div class="panel-head"><div><h2 class="panel-title">${icon('file')}Informe</h2><span class="panel-kicker">Clasificación registrada</span></div></div>
          ${item.informe ? `<div class="report-text">${escapeHtml(item.informe)}</div>` : '<div class="empty-inline">No se recibió un informe textual.</div>'}
          ${item.justificacion && item.justificacion !== item.informe ? `<div class="report-block"><h3>Justificación</h3><div class="report-text">${escapeHtml(item.justificacion)}</div></div>` : ''}
        </section>
        ${item.transcripcion ? `<section class="panel"><div class="panel-head"><div><h2 class="panel-title">${icon('audio')}Transcripción</h2><span class="panel-kicker">Audio procesado por el backend</span></div></div><div class="report-text">${escapeHtml(item.transcripcion)}</div></section>` : ''}
      </div>
      <aside class="detail-side">
        <section class="panel panel--accent">
          <div class="panel-head">
            <div><h2 class="panel-title">${icon('queues')}Colas</h2><span class="panel-kicker">Atención por departamento</span></div>
            <span class="badge badge-info">REAL</span>
          </div>
          <div class="detail-queue-list">${queueMembership}</div>
          ${(item.despachos || []).length ? `<div class="dispatch-list">${item.despachos.map((despacho) => `<div class="about-row"><span>${escapeHtml(departmentLabel(despacho.departamento))} · ${escapeHtml(despacho.unidad || '')}</span><strong>${despacho.estado === 'atendiendo' ? 'ATENDIENDO' : 'EN CAMINO'} · ${Math.max(0, Math.ceil(Number(despacho.restante_seg) || 0))} s</strong></div>`).join('')}</div>` : ''}
          ${!remaining.length ? '<div class="attended-note"><strong>ATENDIDA EN TODAS LAS COLAS</strong>La emergencia ya no figura como activa en ningún departamento.</div>' : '<p class="provider-note">Atender una cola no cierra las demás. Cada departamento mantiene su propio estado.</p>'}
        </section>
        <section class="panel">
          <div class="panel-head"><div><h2 class="panel-title">${icon('location')}Ubicación</h2><span class="panel-kicker">Bogotá · lat/lng</span></div></div>
          ${location}
        </section>
        <section class="panel">
          <div class="panel-head"><div><h2 class="panel-title">${icon('gear')}Acciones</h2><span class="panel-kicker">Navegación rápida</span></div></div>
          <div class="result-actions">
            <a class="btn btn-secondary btn-block" href="#/colas">${icon('queues')}Volver a colas</a>
            <a class="btn btn-ghost btn-block" href="#/mapa">${icon('map')}Abrir mapa</a>
            <a class="btn btn-ghost btn-block" href="#/auditoria">${icon('history')}Auditoría</a>
          </div>
        </section>
      </aside>
    </div>
  </section>`;
}

function renderAttendedDetail(snapshot) {
  return `<section aria-labelledby="attended-title">
    <div class="page-head">
      <div class="page-head-main">
        <a class="back-link" href="#/colas">${icon('left')}Volver a colas</a>
        <span class="eyebrow">Operaciones · Detalle</span>
        <h1 id="attended-title" class="page-title">EMERGENCIA <span class="accent">${escapeHtml(snapshot.id)}</span></h1>
      </div>
    </div>
    <div class="state-panel">
      ${icon('check')}
      <h2>YA NO ESTÁ EN ESTA COLA</h2>
      <p>La emergencia fue marcada como atendida por ${escapeHtml(snapshot.department ? departmentLabel(snapshot.department) : 'el departamento seleccionado')}.${snapshot.remaining > 0 ? ` Permanece activa en ${snapshot.remaining} ${snapshot.remaining === 1 ? 'cola' : 'colas'}.` : ' No quedan colas activas para este reporte.'}</p>
      <div class="state-actions"><a class="btn btn-primary" href="#/colas">${icon('queues')}Ver colas</a><a class="btn btn-secondary" href="#/mapa">${icon('map')}Ver mapa</a></div>
    </div>
  </section>`;
}

function renderDetailMissing(id) {
  return `<section aria-labelledby="missing-title">
    <div class="page-head">
      <div class="page-head-main">
        <a class="back-link" href="#/colas">${icon('left')}Volver a colas</a>
        <span class="eyebrow">Operaciones · Detalle</span>
        <h1 id="missing-title" class="page-title">DETALLE NO <span class="accent">DISPONIBLE</span></h1>
      </div>
    </div>
    <div class="state-panel${state.queues.status === 'error' ? ' is-error' : ''}">
      ${icon(state.queues.status === 'error' ? 'alert' : 'info')}
      <h2>${state.queues.status === 'error' ? 'NO SE PUDO CONSULTAR LA COLA' : 'EMERGENCIA NO ENCONTRADA'}</h2>
      <p>${escapeHtml(state.queues.error || `La emergencia ${id} ya no está activa o no existe en los datos actuales.`)}</p>
      <div class="state-actions">
        <button type="button" class="btn btn-primary" data-action="refresh-detail" data-id="${escapeHtml(id)}">${icon('refresh')}Reintentar</button>
        <a class="btn btn-secondary" href="#/colas">${icon('queues')}Volver a colas</a>
      </div>
    </div>
  </section>`;
}

async function routeDetail(id, token) {
  document.title = `${id} // SGE`;
  if (queueNeedsLoad()) {
    showView(detailLoadingView(id), true);
    await loadQueues();
    if (token !== routeToken) return;
  }
  const item = findQueueItem(id);
  if (item) {
    showView(renderDetailView(item), true);
  } else if (state.lastAttended?.id === id && state.lastAttended.snapshot) {
    showView(renderAttendedDetail(state.lastAttended), true);
  } else {
    showView(renderDetailMissing(id), true);
  }
  startPolling(async () => {
    await loadQueues({ silent: true });
    if (token !== routeToken || activeRoute.name !== 'detalle') return;
    const updated = findQueueItem(id);
    if (updated) repaint(renderDetailView(updated), false);
    else if (state.lastAttended?.id === id && state.lastAttended.snapshot) repaint(renderAttendedDetail(state.lastAttended), false);
  }, state.config.refreshSec * 1000);
}

function auditQueryString(extra = {}) {
  const params = new URLSearchParams();
  const filters = state.audit.filters;
  for (const [key, value] of Object.entries({ tipo: filters.tipo, entidad: filters.entidad, entidad_id: filters.entidadId, q: filters.q, ...extra })) {
    if (value !== '' && value !== null && value !== undefined) params.set(key, value);
  }
  return params.toString();
}

function auditTypeLabel(tipo) {
  if (!tipo) return '?';
  return String(tipo).replace(/\./g, ' ? ').replace(/_/g, ' ');
}

function loadAudit(options = {}) {
  if (state.audit.loading) return Promise.resolve(false);
  state.audit.loading = true;
  state.audit.error = null;
  if (options.silent !== true) repaint(renderAuditView(), false);
  const query = auditQueryString({ limite: state.audit.limit, desplazamiento: state.audit.offset });
  return Promise.all([
    apiRequest(`${endpointFor('auditoria')}?${query}`, { timeout: 25000 }),
    apiRequest(endpointFor('auditoriaResumen'), { timeout: 20000 }).catch(() => null)
  ]).then(([events, summary]) => {
    state.audit = {
      ...state.audit,
      status: 'ready',
      data: Array.isArray(events?.eventos) ? events.eventos : [],
      total: Number(events?.total) || 0,
      summary,
      error: null,
      updatedAt: Date.now(),
      loading: false
    };
    return true;
  }).catch((error) => {
    state.audit = { ...state.audit, status: 'error', error: readableError(error), loading: false };
    if (options.silent !== true) toast('error', 'No se pudo cargar la auditoría', state.audit.error);
    return false;
  });
}

function renderAuditView() {
  const audit = state.audit;
  const summary = audit.summary;
  const inactive = audit.error && !audit.data.length;
  const rows = audit.data.length
    ? audit.data.map((event) => `<tr>
        <td class="mono">${event.id}</td>
        <td>${escapeHtml(event.ocurrido_en || '')}</td>
        <td><span class="badge badge-muted">${escapeHtml(event.actor || 'sistema')}</span></td>
        <td>${escapeHtml(event.descripcion || auditTypeLabel(event.tipo))}<br><span class="mono muted">${escapeHtml(auditTypeLabel(event.tipo))}</span></td>
        <td>${escapeHtml(event.entidad || '')}${event.entidad_id ? ` ? ${escapeHtml(event.entidad_id)}` : ''}</td>
        <td>${/atendida|detenida|error|eliminada/.test(event.tipo || '') ? '<span class="badge badge-danger">cambio</span>' : '<span class="badge badge-success">evento</span>'}</td>
        <td><button type="button" class="btn btn-small btn-ghost" data-action="audit-open" data-id="${event.id}">${icon('external')}Ver</button></td>
      </tr>`).join('')
    : `<tr><td colspan="7" class="muted">${inactive ? 'PostgreSQL no está disponible o la auditoría está desactivada.' : 'No hay eventos para los filtros actuales.'}</td></tr>`;
  const topTypes = summary?.por_tipo?.length
    ? summary.por_tipo.slice(0, 6).map((item) => `<div class="about-row"><span>${escapeHtml(auditTypeLabel(item.tipo))}</span><strong>${item.total}</strong></div>`).join('')
    : '<div class="empty-inline">Sin actividad registrada.</div>';
  const pages = Math.max(1, Math.ceil((audit.total || 0) / audit.limit));
  const current = Math.floor(audit.offset / audit.limit) + 1;
  return `<section aria-labelledby="audit-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Trazabilidad · PostgreSQL</span>
        <h1 id="audit-title" class="page-title">REGISTRO DE <span class="accent">AUDITORÍA</span></h1>
        <p class="lead">Cada reporte, clasificación, atención, unidad y encuesta queda sellado en una tabla append-only con hash encadenado.</p>
      </div>
      <div class="page-head-actions">
        <button type="button" class="btn btn-secondary" data-action="audit-refresh" ${audit.loading ? 'disabled' : ''}>${icon('refresh')}${audit.loading ? 'Actualizando?' : 'Actualizar'}</button>
        <a class="btn btn-primary" href="${endpointFor('auditoriaCsv')}?${auditQueryString()}" download>${icon('upload')}Exportar CSV</a>
      </div>
    </div>
    ${audit.error ? `<div class="status-detail is-warn"><strong>Auditoría con problemas</strong><p>${escapeHtml(audit.error)}</p></div>` : ''}
    <div class="audit-grid">
      <section class="panel audit-summary">
        <div class="panel-head"><div><h2 class="panel-title">${icon('history')}Resumen</h2><span class="panel-kicker">Base de datos</span></div></div>
        <div class="audit-metrics">
          <div class="audit-metric"><span>EVENTOS</span><strong>${audit.total}</strong></div>
          <div class="audit-metric"><span>ÚLTIMO</span><strong>${summary?.ultimo ? escapeHtml(formatDate(summary.ultimo)) : '?'}</strong></div>
          <div class="audit-metric"><span>DB</span><strong class="${state.health.data?.raw?.auditoria?.conectada ? 'text-ok' : 'text-warn'}">${state.health.data?.raw?.auditoria?.estado || 'local'}</strong></div>
        </div>
        <div class="about-list">${topTypes}</div>
        <p class="map-mode-note">Tabla <span class="mono">auditoria.eventos</span> ? triggers + eventos del motor C++ ? SHA-256 encadenado.</p>
      </section>
      <section class="panel">
        <div class="panel-head"><div><h2 class="panel-title">${icon('queues')}Filtros</h2><span class="panel-kicker">Consulta SQL</span></div></div>
        <div class="filter-grid">
          <label class="field"><span class="field-label">Tipo</span><input class="input" data-field="audit-tipo" value="${escapeHtml(audit.filters.tipo)}" placeholder="emergencia.creada"></label>
          <label class="field"><span class="field-label">Entidad</span><input class="input" data-field="audit-entidad" value="${escapeHtml(audit.filters.entidad)}" placeholder="emergencia, unidad?"></label>
          <label class="field"><span class="field-label">ID o referencia</span><input class="input" data-field="audit-id" value="${escapeHtml(audit.filters.entidadId)}" placeholder="EMG-1001, AMB-01, ENC-1001"></label>
          <label class="field"><span class="field-label">Texto</span><input class="input" data-field="audit-q" value="${escapeHtml(audit.filters.q)}" placeholder="zona, actor, descripción?"></label>
        </div>
        <div class="sim-actions">
          <button type="button" class="btn btn-small btn-primary" data-action="audit-filter">${icon('check')}Aplicar</button>
          <button type="button" class="btn btn-small btn-ghost" data-action="audit-clear">${icon('x')}Limpiar</button>
        </div>
      </section>
    </div>
    <section class="panel audit-table-panel">
      <div class="panel-head">
        <div><h2 class="panel-title">${icon('text')}Eventos</h2><span class="panel-kicker">${audit.total} registros · página ${current} de ${pages}</span></div>
        <span class="live-tag ${audit.error ? 'is-warn' : 'is-live'}">${audit.updatedAt ? `ACT. ${escapeHtml(timeAgo(audit.updatedAt))}` : 'SIN SYNC'}</span>
      </div>
      <div class="table-wrap">
        <table class="data-table audit-table">
          <thead><tr><th>#</th><th>Fecha</th><th>Actor</th><th>Tipo</th><th>Entidad</th><th>Clase</th><th></th></tr></thead>
          <tbody>${rows}</tbody>
        </table>
      </div>
      <div class="pagination">
        <button type="button" class="btn btn-small btn-secondary" data-action="audit-page" data-offset="0" ${current <= 1 ? 'disabled' : ''}>Inicio</button>
        <button type="button" class="btn btn-small btn-secondary" data-action="audit-page" data-offset="${Math.max(0, audit.offset - audit.limit)}" ${current <= 1 ? 'disabled' : ''}>Anterior</button>
        <span class="mono muted">${audit.offset + 1}?${Math.min(audit.offset + audit.limit, audit.total)} de ${audit.total}</span>
        <button type="button" class="btn btn-small btn-secondary" data-action="audit-page" data-offset="${audit.offset + audit.limit}" ${current >= pages ? 'disabled' : ''}>Siguiente</button>
        <button type="button" class="btn btn-small btn-secondary" data-action="audit-page" data-offset="${(pages - 1) * audit.limit}" ${current >= pages ? 'disabled' : ''}>Final</button>
      </div>
    </section>
  </section>`;
}

async function routeAudit(token) {
  document.title = 'Auditoría // SGE';
  showView(renderAuditView(), true);
  if (!state.audit.updatedAt || Date.now() - state.audit.updatedAt > 15000) {
    await loadAudit({ silent: true });
    if (token !== routeToken) return;
    showView(renderAuditView(), false);
  }
  startPolling(async () => {
    await loadAudit({ silent: true });
    if (token === routeToken && activeRoute.name === 'auditoria') showView(renderAuditView(), false);
  }, 15000);
}

function openAuditDialog(event) {
  if (!event) return;
  const cambios = isObject(event.cambios) ? event.cambios : {};
  const filasCambio = Object.entries(cambios).map(([campo, valores]) => {
    const antes = isObject(valores) ? valores.antes : null;
    const despues = isObject(valores) ? valores.despues : null;
    return `<tr><td>${escapeHtml(campo)}</td><td>${escapeHtml(antes ?? '—')}</td><td>${escapeHtml(despues ?? '—')}</td></tr>`;
  }).join('');
  const datos = isObject(event.datos) ? event.datos : {};
  const filasDato = Object.entries(datos).map(([campo, valor]) => `<tr><td>${escapeHtml(campo)}</td><td colspan="2">${escapeHtml(typeof valor === 'object' ? JSON.stringify(valor) : valor)}</td></tr>`).join('');
  openDialog({
    title: `Evento #${event.id} · ${event.descripcion || auditTypeLabel(event.tipo)}`,
    body: `<div class="about-list">
      <div class="about-row"><span>Fecha</span><strong>${escapeHtml(event.ocurrido_en || '')}</strong></div>
      <div class="about-row"><span>Actor</span><strong>${escapeHtml(event.actor || '')}</strong></div>
      <div class="about-row"><span>Entidad</span><strong>${escapeHtml(event.entidad || '')}${event.entidad_id ? ` · ${escapeHtml(event.entidad_id)}` : ''}</strong></div>
    </div>
    <div class="table-wrap"><table class="data-table"><thead><tr><th>Campo</th><th>Antes</th><th>Después</th></tr></thead><tbody>${filasCambio || filasDato || '<tr><td colspan="3" class="muted">Sin detalle adicional.</td></tr>'}</tbody></table></div>`,
    confirmLabel: 'Cerrar',
    cancelLabel: null
  });
}

async function loadSurveys(options = {}) {
  if (state.surveys.loading) return false;
  state.surveys.loading = true;
  const range = options.range || state.surveys.range;
  try {
    const base = await apiRequest(endpointFor('encuestas'), { timeout: 20000 });
    let rangeItems = null;
    if (range && (range.min !== 1 || range.max !== 5)) {
      const filtered = await apiRequest(`${endpointFor('encuestasRango')}?min=${range.min}&max=${range.max}`, { timeout: 20000 });
      rangeItems = Array.isArray(filtered?.encuestas) ? filtered.encuestas : [];
    }
    state.surveys = {
      status: 'ready',
      data: base,
      range,
      rangeItems,
      error: null,
      loading: false,
      updatedAt: Date.now()
    };
    return true;
  } catch (error) {
    state.surveys = { ...state.surveys, status: 'error', error: readableError(error), loading: false };
    if (!options.silent) toast('error', 'No se pudieron cargar las encuestas', state.surveys.error);
    return false;
  }
}

function renderSurveyView() {
  const surveys = state.surveys;
  const data = surveys.data;
  const items = surveys.rangeItems || data?.encuestas || [];
  const hist = data?.histograma || {};
  const max = Math.max(1, ...[1, 2, 3, 4, 5].map((n) => Number(hist[n] || 0)));
  const bars = [1, 2, 3, 4, 5].map((n) => {
    const count = Number(hist[n] || 0);
    const height = Math.max(4, Math.round((count / max) * 100));
    return `<div class="histogram-col"><span class="histogram-count">${count}</span><div class="histogram-bar sev-${n}" style="height:${height}%"></div><span class="histogram-label">${n}?</span></div>`;
  }).join('');
  const min = data?.minimo;
  const maxItem = data?.maximo;
  const range = surveys.range || { min: 1, max: 5 };
  const rows = items.length
    ? items.map((item) => `<tr>
        <td class="mono">${escapeHtml(item.id)}</td>
        <td>${escapeHtml(item.telefonoUsuario || '?')}</td>
        <td>${deptChip(item.departamento)}</td>
        <td><span class="stars">${'?'.repeat(Number(item.calificacion) || 0)}${'?'.repeat(5 - (Number(item.calificacion) || 0))}</span></td>
        <td>${escapeHtml(item.comentario || '')}</td>
        <td><button type="button" class="btn btn-small btn-danger-outline" data-action="survey-delete" data-id="${escapeHtml(item.id)}" data-calificacion="${item.calificacion}">${icon('trash')}Eliminar</button></td>
      </tr>`).join('')
    : `<tr><td colspan="6" class="muted">No hay encuestas en el rango seleccionado.</td></tr>`;
  return `<section aria-labelledby="surveys-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Satisfacción · árbol binario de búsqueda</span>
        <h1 id="surveys-title" class="page-title">ENCUESTAS DE <span class="accent">SATISFACCIÓN</span></h1>
        <p class="lead">El ABB ordena por (calificación, id). El histograma, el mínimo y el máximo salen de un recorrido in-order O(n); el rango se poda en O(h + k).</p>
      </div>
      <div class="page-head-actions">
        <button type="button" class="btn btn-secondary" data-action="survey-refresh" ${surveys.loading ? 'disabled' : ''}>${icon('refresh')}${surveys.loading ? 'Cargando?' : 'Actualizar'}</button>
        <button type="button" class="btn btn-primary" data-action="survey-regenerate">${icon('spark')}Generar muestras</button>
      </div>
    </div>
    ${surveys.error ? `<div class="status-detail is-warn"><strong>Encuestas no disponibles</strong><p>${escapeHtml(surveys.error)}</p></div>` : ''}
    <div class="survey-grid">
      <section class="panel histogram-panel">
        <div class="panel-head"><div><h2 class="panel-title">${icon('survey')}Distribución</h2><span class="panel-kicker">${data?.total || 0} encuestas</span></div></div>
        <div class="histogram">${bars}</div>
      </section>
      <section class="panel"><div class="panel-head"><div><h2 class="panel-title">${icon('alert')}Peor encuesta</h2><span class="panel-kicker">Mínimo del ABB</span></div></div>
        ${min ? `<div class="about-list"><div class="about-row"><span>${escapeHtml(min.id)}</span><strong>${'?'.repeat(Number(min.calificacion) || 0)}</strong></div><div class="about-row"><span>${escapeHtml(min.comentario || '')}</span><strong>${escapeHtml(departmentLabel(min.departamento))}</strong></div></div>` : '<div class="empty-inline">Sin datos.</div>'}
      </section>
      <section class="panel"><div class="panel-head"><div><h2 class="panel-title">${icon('check')}Mejor encuesta</h2><span class="panel-kicker">Máximo del ABB</span></div></div>
        ${maxItem ? `<div class="about-list"><div class="about-row"><span>${escapeHtml(maxItem.id)}</span><strong>${'?'.repeat(Number(maxItem.calificacion) || 0)}</strong></div><div class="about-row"><span>${escapeHtml(maxItem.comentario || '')}</span><strong>${escapeHtml(departmentLabel(maxItem.departamento))}</strong></div></div>` : '<div class="empty-inline">Sin datos.</div>'}
      </section>
    </div>
    <section class="panel">
      <div class="panel-head"><div><h2 class="panel-title">${icon('queues')}Búsqueda por rango</h2><span class="panel-kicker">Poda del árbol · O(h + k)</span></div><span class="badge badge-muted">${range.min}? ? ${range.max}?</span></div>
      <div class="sim-actions">
        <button type="button" class="btn btn-small btn-secondary" data-action="survey-range" data-min="1" data-max="5">Todas</button>
        <button type="button" class="btn btn-small btn-secondary" data-action="survey-range" data-min="1" data-max="2">Críticas 1–2★</button>
        <button type="button" class="btn btn-small btn-secondary" data-action="survey-range" data-min="3" data-max="3">Regulares 3?</button>
        <button type="button" class="btn btn-small btn-secondary" data-action="survey-range" data-min="4" data-max="5">Positivas 4?5?</button>
      </div>
    </section>
    <div class="survey-layout">
      <section class="panel">
        <div class="panel-head"><div><h2 class="panel-title">${icon('text')}Encuestas</h2><span class="panel-kicker">${items.length} en vista</span></div></div>
        <div class="table-wrap"><table class="data-table"><thead><tr><th>ID</th><th>Teléfono</th><th>Departamento</th><th>Calificación</th><th>Comentario</th><th></th></tr></thead><tbody>${rows}</tbody></table></div>
      </section>
      <aside class="panel">
        <div class="panel-head"><div><h2 class="panel-title">${icon('plus')}Nueva encuesta</h2><span class="panel-kicker">Inserta en el ABB</span></div></div>
        <form data-form="survey" class="stack">
          <label class="field"><span class="field-label">Teléfono</span><input class="input" name="telefonoUsuario" placeholder="3001234567" required></label>
          <label class="field"><span class="field-label">Departamento</span><select class="select" name="departamento">${Object.entries(DEPARTMENTS).map(([key, dept]) => `<option value="${key}">${escapeHtml(dept.label)}</option>`).join('')}</select></label>
          <label class="field"><span class="field-label">Calificación</span><select class="select" name="calificacion">${[5, 4, 3, 2, 1].map((n) => `<option value="${n}">${n} ?</option>`).join('')}</select></label>
          <label class="field"><span class="field-label">Comentario</span><textarea class="textarea" name="comentario" maxlength="400" placeholder="¿Cómo fue la atenciónón?"></textarea></label>
          <button type="submit" class="btn btn-primary">${icon('send')}Insertar encuesta</button>
        </form>
      </aside>
    </div>
  </section>`;
}

async function routeSurveys(token) {
  document.title = 'Encuestas // SGE';
  showView(renderSurveyView(), true);
  await loadSurveys({ silent: true });
  if (token !== routeToken) return;
  showView(renderSurveyView(), false);
  startPolling(async () => {
    await loadSurveys({ silent: true });
    if (token === routeToken && activeRoute.name === 'encuestas') showView(renderSurveyView(), false);
  }, 30000);
}

function renderConfigView() {
  return `<section aria-labelledby="config-title">
    <div class="page-head">
      <div class="page-head-main">
        <span class="eyebrow">Configuración · Entorno local</span>
        <h1 id="config-title" class="page-title">AJUSTES DEL <span class="accent">SISTEMA</span></h1>
        <p class="lead">Define la URL del backend y el proveedor LLM. Las claves del proveedor permanecen en el servidor.</p>
      </div>
      <div class="page-head-actions">
        <a class="btn btn-secondary" href="#/estado">${icon('pulse')}Ver estado</a>
      </div>
    </div>
    <form id="config-form" class="settings-layout" novalidate>
      <div class="settings-stack">
        <section class="panel settings-section">
          <div class="panel-head"><div><h2 class="panel-title">${icon('wifi')}Conexión</h2><span class="panel-kicker">Backend de clasificación</span></div></div>
          <label class="field">
            <span class="field-label">URL base de la API <span class="field-hint">Vacío = mismo origen</span></span>
            <input class="input" name="apiBase" type="text" inputmode="url" autocomplete="off" value="${escapeHtml(state.config.apiBase)}" placeholder="https://api.ejemplo.com">
          </label>
          <label class="field">
            <span class="field-label">Proveedor LLM</span>
            <input class="input" name="provider" type="text" list="provider-options" autocomplete="off" value="${escapeHtml(state.config.provider)}" placeholder="laya">
            <datalist id="provider-options"><option value="laya"></option><option value="jev"></option><option value="reglas"></option></datalist>
          </label>
          <div class="form-grid">
            <label class="field">
              <span class="field-label">Refresco de colas</span>
              <select class="select" name="refreshSec">
                ${[10, 12, 15].map((seconds) => `<option value="${seconds}"${state.config.refreshSec === seconds ? ' selected' : ''}>${seconds} segundos</option>`).join('')}
              </select>
            </label>
            <label class="field">
              <span class="field-label">Límite de audio</span>
              <select class="select" name="audioMaxMb">
                ${[10, 15, 25, 30].map((size) => `<option value="${size}"${state.config.audioMaxMb === size ? ' selected' : ''}>${size} MB</option>`).join('')}
              </select>
            </label>
          </div>
          <div class="form-note">Si la interfaz y la API están en orígenes distintos, el backend debe permitir CORS. Las rutas se resuelven contra la URL base o contra el origen actual.</div>
          <div class="settings-actions">
            <button type="submit" class="btn btn-primary">${icon('check')}Guardar configuración</button>
            <button type="button" class="btn btn-secondary" data-action="config-test">${icon('wifi')}Probar conexión</button>
            <button type="button" class="btn btn-ghost" data-action="config-reset">${icon('refresh')}Restablecer</button>
          </div>
        </section>
        <section class="panel settings-section">
          <div class="panel-head"><div><h2 class="panel-title">${icon('queues')}Motor de operaciones</h2><span class="panel-kicker">C++ ? Docker</span></div><span class="badge badge-success">REAL</span></div>
          <p class="panel-sub">Las colas, atenciones, unidades y coordenadas se consultan al servidor C++ en <span class="mono">/api/...</span>. No hay modo simulación ni datos locales de prueba.</p>
          <div class="about-list">
            <div class="about-row"><span>Colas</span><strong>/api/colas</strong></div>
            <div class="about-row"><span>Unidades</span><strong>/api/unidades</strong></div>
            <div class="about-row"><span>Persistencia</span><strong>Memoria del motor C++</strong></div>
            <div class="about-row"><span>Datos de prueba</span><strong>Deshabilitados</strong></div>
          </div>
        </section>
        <section class="panel settings-section">
          <div class="panel-head"><div><h2 class="panel-title">${icon('shield')}Recursos</h2><span class="panel-kicker">Unidades reales del motor C++</span></div><span class="badge badge-muted">${state.units.data.length} registradas</span></div>
          <div class="form-grid">
            <label class="field"><span class="field-label">Identificador</span><input id="unit-id" class="input" type="text" placeholder="AMB-001" autocomplete="off"></label>
            <label class="field"><span class="field-label">Departamento</span><select id="unit-department" class="select">${Object.entries(DEPARTMENTS).map(([key, value]) => `<option value="${key}">${escapeHtml(value.label)}</option>`).join('')}</select></label>
            <label class="field"><span class="field-label">Latitud</span><input id="unit-lat" class="input" type="number" min="-90" max="90" step="0.00001" placeholder="4.6483"></label>
            <label class="field"><span class="field-label">Longitud</span><input id="unit-lng" class="input" type="number" min="-180" max="180" step="0.00001" placeholder="-74.0833"></label>
            <label class="field"><span class="field-label">Efectividad</span><input id="unit-efectividad" class="input" type="number" min="0.1" step="0.1" value="1.0"></label>
            <label class="field"><span class="field-label">Velocidad</span><input id="unit-velocidad" class="input" type="number" min="1" step="1" value="30"></label>
          </div>
          <div class="settings-actions">
            <button type="button" class="btn btn-primary" data-action="config-add-unit">${icon('plus')}Agregar unidad</button>
            <button type="button" class="btn btn-secondary" data-action="config-refresh-units" ${state.units.loading ? 'disabled' : ''}>${icon('refresh')}${state.units.loading ? 'Actualizando…' : 'Actualizar unidades'}</button>
          </div>
          <div class="units-list">
            ${state.units.data.length ? state.units.data.map((unit) => `<div class="unit-row"><div><strong>${escapeHtml(unit.nombre || unit.id)}</strong><span>${escapeHtml(departmentLabel(unit.departamento))} · ${escapeHtml(unit.estado)}</span></div><span class="badge ${unit.disponible ? 'badge-success' : 'badge-muted'}">${unit.disponible ? 'DISPONIBLE' : 'EN SERVICIO'}</span></div>`).join('') : `<div class="empty-inline">${state.units.loading ? 'Cargando unidades…' : state.units.error ? 'No se pudieron cargar las unidades.' : 'No hay unidades registradas. Agrega la primera arriba.'}</div>`}
          </div>
        </section>
        <section class="panel settings-section">
          <div class="panel-head"><div><h2 class="panel-title">${icon('history')}Auditoría</h2><span class="panel-kicker">PostgreSQL · append-only</span></div><span class="badge badge-muted">${state.audit.total || 0} eventos</span></div>
          <p class="panel-sub">El panel no guarda historial local. Cada acción se registra en la base con actor, entidad, payload JSON y hash encadenado.</p>
          <div class="settings-actions">
            <a class="btn btn-secondary" href="#/auditoria">${icon('history')}Abrir auditoría</a>
            <a class="btn btn-ghost" href="${endpointFor('auditoriaCsv')}" download>${icon('upload')}Exportar CSV</a>
          </div>
        </section>
      </div>
      <aside class="side-stack">
        <section class="panel">
          <div class="panel-head"><div><h2 class="panel-title">${icon('info')}Acerca de</h2><span class="panel-kicker">Sistema de Gestión de Emergencias</span></div></div>
          <div class="about-list">
            <div class="about-row"><span>Versión</span><strong>1.0.0</strong></div>
            <div class="about-row"><span>Frontend</span><strong>HTML · CSS · JS</strong></div>
            <div class="about-row"><span>Auditoría</span><strong>PostgreSQL</strong></div>
            <div class="about-row"><span>Mapa</span><strong>Bogotá · Leaflet</strong></div>
            <div class="about-row"><span>Clasificador</span><strong>Backend real</strong></div>
            <div class="about-row"><span>API de colas</span><strong>/api/colas</strong></div>
            <div class="about-row"><span>Claves de API</span><strong>Nunca en el cliente</strong></div>
          </div>
          <p class="provider-note">Esta interfaz no solicita, muestra ni almacena claves de OpenRouter ni de ningún proveedor LLM.</p>
        </section>
        <section class="panel">
          <div class="panel-head"><div><h2 class="panel-title">${icon('queues')}Rutas</h2><span class="panel-kicker">Contrato usado por la interfaz</span></div></div>
          <div class="about-list">
            ${Object.entries(DEFAULT_ENDPOINTS).map(([key, path]) => `<div class="about-row"><span>${escapeHtml(key)}</span><strong>${escapeHtml(path)}</strong></div>`).join('')}
          </div>
        </section>
      </aside>
    </form>
  </section>`;
}

async function attendRemote(item, department) {
  const base = endpointFor('emergencias').replace(/\/+$/, '');
  const identifier = encodeURIComponent(item.id);
  const body = { departamento: department, atendida: true };
  try {
    return await apiRequest(`${base}/${identifier}/atender`, {
      method: 'POST',
      body,
      timeout: 30000
    });
  } catch (error) {
    if (error instanceof AppError && (error.status === 404 || error.status === 405)) {
      return apiRequest(`${base}/${identifier}`, {
        method: 'PATCH',
        body,
        timeout: 30000
      });
    }
    throw error;
  }
}

function paintActiveDataView() {
  if (activeRoute.name === 'colas') {
    repaint(renderColasView(), false);
    return;
  }
  if (activeRoute.name === 'mapa') {
    updateMapSide();
    return;
  }
  if (activeRoute.name === 'detalle') {
    const item = findQueueItem(activeRoute.id);
    if (item) repaint(renderDetailView(item), false);
    else if (state.lastAttended?.id === activeRoute.id && state.lastAttended.snapshot) repaint(renderAttendedDetail(state.lastAttended), false);
    else repaint(renderDetailMissing(activeRoute.id), false);
  }
}

async function promptAttend(item, presetDepartment) {
  if (!item) return;
  const available = remainingDepartments(item);
  if (!available.length) {
    toast('warn', 'Sin colas activas', 'La emergencia ya fue atendida en todos sus departamentos.');
    return;
  }
  const defaultDepartment = available.includes(presetDepartment) ? presetDepartment : available[0];
  const options = available.map((department) => `<label class="od-row" style="cursor:pointer;justify-content:flex-start">
      <input type="radio" name="attend-department" value="${escapeHtml(department)}"${department === defaultDepartment ? ' checked' : ''}>
      <span>${escapeHtml(departmentLabel(department))}</span>
    </label>`).join('');
  const result = await openDialog({
    title: 'Marcar como atendida',
    body: `<p>Confirma la atención de <strong>${escapeHtml(item.id)}</strong>. La emergencia seguirá visible en las demás colas de departamento.</p>
      <div class="modal-check"><div class="od-stack" style="gap:10px;width:100%"><span class="field-label" style="margin-bottom:2px">Departamento que atiende</span>${options}</div></div>
      <div class="warning"><strong>Acción por cola.</strong> Esta operación no elimina la emergencia de los otros servicios ni borra su historial.</div>`,
    confirmLabel: 'Confirmar atención',
    onConfirm(modal) {
      const selected = modal.querySelector('input[name="attend-department"]:checked');
      return selected ? selected.value : false;
    }
  });
  if (!result) return;
  await attendEmergency(item, result);
}

async function attendEmergency(item, department) {
  if (!item || !department || state.attending) return;
  state.attending = { id: item.id, department };
  paintActiveDataView();
  try {
    await attendRemote(item, department);
    item.atenciones = { ...(item.atenciones || {}), [department]: true };
    state.attendedOverrides[`${item.id}|${department}`] = true;
    const snapshot = {
      ...item,
      departamentos: [...item.departamentos],
      atenciones: { ...item.atenciones }
    };
    const remaining = remainingDepartments(item).length;
    state.lastAttended = {
      id: item.id,
      department,
      remaining,
      snapshot
    };
    toast('success', `${departmentLabel(department)} atendió la emergencia`, remaining > 0 ? `Sigue activa en ${remaining} ${remaining === 1 ? 'cola' : 'colas'}.` : 'Se cerraron todas sus colas.');
    await loadQueues({ silent: true });
    state.attending = null;
    paintActiveDataView();
  } catch (error) {
    state.attending = null;
    paintActiveDataView();
    toast('error', 'No se pudo marcar como atendida', readableError(error));
  }
}

function normalizeApiBase(value) {
  let base = String(value || '').trim();
  if (!base) return '';
  if (base.startsWith('/')) return base.replace(/\/+$/, '');
  if (!/^https?:\/\//i.test(base)) {
    if (/^(localhost|127\.0\.0\.1|0\.0\.0\.0|\[::1\])(:\d+)?(\/.*)?$/i.test(base)) base = `http://${base}`;
    else throw new AppError('La URL base debe comenzar con http://, https:// o /.', { type: 'validation' });
  }
  try {
    const parsed = new URL(base);
    if (!['http:', 'https:'].includes(parsed.protocol)) throw new Error('protocol');
    return base.replace(/\/+$/, '');
  } catch {
    throw new AppError('La URL base no es válida. Ejemplo: https://api.ejemplo.com', { type: 'validation' });
  }
}

function saveConfigFromForm(form, options = {}) {
  if (!form) return false;
  const data = new FormData(form);
  const previous = {
    apiBase: state.config.apiBase,
    provider: state.config.provider
  };
  const apiBase = normalizeApiBase(data.get('apiBase'));
  const provider = String(data.get('provider') || '').trim() || 'laya';
  const refreshSec = [10, 12, 15].includes(Number(data.get('refreshSec'))) ? Number(data.get('refreshSec')) : state.config.refreshSec;
  const audioMaxMb = [10, 15, 25, 30].includes(Number(data.get('audioMaxMb'))) ? Number(data.get('audioMaxMb')) : state.config.audioMaxMb;
  state.config = normalizeConfig({
    ...state.config,
    apiBase,
    provider,
    refreshSec,
    audioMaxMb
  });
  persistConfig();
  const connectionChanged = previous.apiBase !== state.config.apiBase || previous.provider !== state.config.provider;
  if (connectionChanged) {
    state.health = {
      status: 'idle',
      data: null,
      error: null,
      checkedAt: null,
      loading: false,
      failureType: null
    };
    resetQueueState();
  }
  updateChrome();
  if (!options.silent) toast('success', 'Configuración guardada', connectionChanged ? 'Se reiniciaron los datos operativos para aplicar los cambios.' : 'Los ajustes se guardaron en este navegador.');
  if (activeRoute.name === 'config') repaint(renderConfigView(), false);
  return true;
}

async function handleConfigSubmit(form) {
  try {
    saveConfigFromForm(form);
  } catch (error) {
    toast('error', 'Configuración no válida', readableError(error));
  }
}

async function testConfiguration() {
  const form = document.getElementById('config-form');
  if (!form) return;
  try {
    saveConfigFromForm(form, { silent: true });
    toast('info', 'Probando conexión', `Consultando ${endpointFor('salud')}…`, 3000);
    await refreshHealth({ manual: true });
    if (activeRoute.name === 'config') repaint(renderConfigView(), false);
  } catch (error) {
    toast('error', 'No se pudo probar', readableError(error));
  }
}

async function addUnitFromForm() {
  const id = String(document.getElementById('unit-id')?.value || '').trim();
  const department = String(document.getElementById('unit-department')?.value || '').trim();
  const rawLat = String(document.getElementById('unit-lat')?.value || '').trim();
  const rawLng = String(document.getElementById('unit-lng')?.value || '').trim();
  const efectividad = Number(document.getElementById('unit-efectividad')?.value || 1);
  const velocidad = Number(document.getElementById('unit-velocidad')?.value || 30);
  const lat = Number(rawLat);
  const lng = Number(rawLng);
  if (!id) {
    toast('error', 'Falta el identificador', 'Escribe el ID real de la unidad.');
    return;
  }
  if (!rawLat || !rawLng || !Number.isFinite(lat) || !Number.isFinite(lng) || lat < -90 || lat > 90 || lng < -180 || lng > 180) {
    toast('error', 'Ubicación inválida', 'Latitud y longitud deben ser coordenadas reales de Bogotá.');
    return;
  }
  if (!Number.isFinite(efectividad) || efectividad <= 0 || !Number.isFinite(velocidad) || velocidad <= 0) {
    toast('error', 'Parámetros inválidos', 'Efectividad y velocidad deben ser mayores que cero.');
    return;
  }
  try {
    await apiRequest(endpointFor('unidades'), {
      method: 'POST',
      body: { id, departamento: department, lat, lng, efectividad, velocidad },
      timeout: 20000
    });
    document.getElementById('unit-id').value = '';
    document.getElementById('unit-lat').value = '';
    document.getElementById('unit-lng').value = '';
    toast('success', 'Unidad registrada', `${id} quedó disponible para ${departmentLabel(department)}.`);
    await loadUnits({ silent: true });
    if (activeRoute.name === 'config') repaint(renderConfigView(), false);
  } catch (error) {
    toast('error', 'No se pudo registrar la unidad', readableError(error));
  }
}

async function resetConfiguration() {
  const confirmed = await confirmDialog(
    'Restablecer configuración',
    '<p>Se restaurarán la URL base vacía, el proveedor <strong>laya</strong> y el refresco de 12 segundos. El historial local no se borra.</p>',
    'Restablecer',
    false
  );
  if (!confirmed) return;
  state.config = normalizeConfig(null);
  persistConfig();
  state.health = {
    status: 'idle',
    data: null,
    error: null,
    checkedAt: null,
    loading: false,
    failureType: null
  };
  resetQueueState();
  updateChrome();
  if (activeRoute.name === 'config') repaint(renderConfigView(), false);
  toast('success', 'Configuración restablecida', 'Los valores predeterminados están activos.');
}

async function startSimulation() {
  const interval = clamp(Number(document.getElementById('sim-interval')?.value || state.simulation.interval || 15), 5, 3600);
  try {
    const payload = await apiRequest(endpointFor('simulacionIniciar'), {
      method: 'POST',
      body: { intervalo_seg: interval },
      timeout: 20000
    });
    state.simulation = { status: 'ready', data: payload, error: null, loading: false, interval };
    updateMapSide();
    toast('success', 'Simulación activa', `Se generará una emergencia cada ${interval} s en Bogotá.`);
  } catch (error) {
    toast('error', 'No se pudo iniciar la simulación', readableError(error));
  }
}

async function startAutomation() {
  const speed = clamp(Number(document.getElementById('auto-speed')?.value || state.automation.data?.minutos_por_segundo || 1), 0.05, 60);
  try {
    const payload = await apiRequest(endpointFor('automatizacionIniciar'), {
      method: 'POST',
      body: { minutos_por_segundo: speed },
      timeout: 20000
    });
    state.automation = { status: 'ready', data: payload, error: null, loading: false };
    updateMapSide();
    toast('success', 'Auto-despacho activo', `El reloj avanza ${speed} min por segundo.`);
  } catch (error) {
    toast('error', 'No se pudo activar el auto-despacho', readableError(error));
  }
}

async function stopAutomation() {
  try {
    const payload = await apiRequest(endpointFor('automatizacionDetener'), { method: 'POST', timeout: 20000 });
    state.automation = { status: 'ready', data: payload, error: null, loading: false };
    updateMapSide();
    toast('info', 'Auto-despacho pausado', 'Las atenciones en curso se congelan hasta reanudar.');
  } catch (error) {
    toast('error', 'No se pudo pausar el auto-despacho', readableError(error));
  }
}

async function automationStep() {
  try {
    const payload = await apiRequest(endpointFor('automatizacionPaso'), {
      method: 'POST',
      body: { minutos: 1 },
      timeout: 20000
    });
    state.automation = { status: 'ready', data: payload, error: null, loading: false };
    await Promise.all([loadQueues({ silent: true }), loadUnits({ silent: true })]);
    updateMapSide();
  } catch (error) {
    toast('error', 'No se pudo avanzar la automatización', readableError(error));
  }
}

async function stopSimulation() {
  try {
    const payload = await apiRequest(endpointFor('simulacionDetener'), { method: 'POST', timeout: 20000 });
    state.simulation = { status: 'ready', data: payload, error: null, loading: false, interval: payload?.intervalo_seg || state.simulation.interval };
    updateMapSide();
    toast('info', 'Simulación detenida', `${payload?.generadas || 0} emergencias generadas en total.`);
  } catch (error) {
    toast('error', 'No se pudo detener la simulación', readableError(error));
  }
}

async function simulationStep() {
  const cantidad = clamp(Number(document.getElementById('sim-count')?.value || 1), 1, 100);
  try {
    const payload = await apiRequest(endpointFor('simulacionPaso'), {
      method: 'POST',
      body: { cantidad },
      timeout: 30000
    });
    await Promise.all([loadQueues({ silent: true }), loadSimulationState()]);
    updateMapSide();
    toast('success', 'Emergencias generadas', `${payload?.generadas || cantidad} reportes aleatorios en localidades de Bogotá.`);
  } catch (error) {
    toast('error', 'No se pudo generar la emergencia', readableError(error));
  }
}

async function regenerateFleet() {
  const confirmed = await confirmDialog(
    'Regenerar flota',
    '<p>Se eliminarán las unidades actuales y se crearán 3 por departamento dentro de sus zonas de la ciudad. Las atenciones activas quedarán sin unidad asignada.</p>',
    'Regenerar',
    true
  );
  if (!confirmed) return;
  try {
    const payload = await apiRequest(endpointFor('flotaRegenerar'), {
      method: 'POST',
      body: { por_departamento: 3, persistir: true },
      timeout: 30000
    });
    await loadUnits({ silent: true });
    toast('success', 'Flota regenerada', `${payload?.unidades?.length || 0} unidades ubicadas al azar en sus zonas.`);
    updateMapSide();
  } catch (error) {
    toast('error', 'No se pudo regenerar la flota', readableError(error));
  }
}

async function initializeOperation() {
  const confirmed = await confirmDialog(
    'Reiniciar operación',
    '<p>Se vaciarán colas, unidades y encuestas; luego se creará una flota aleatoria y 10 emergencias iniciales. Los eventos de auditoría se conservan.</p>',
    'Reiniciar',
    true
  );
  if (!confirmed) return;
  try {
    const payload = await apiRequest(endpointFor('inicializar'), {
      method: 'POST',
      body: { unidades_por_departamento: 3, emergencias_iniciales: 10 },
      timeout: 60000
    });
    await Promise.all([loadQueues({ silent: true }), loadUnits({ silent: true }), loadSimulationState(), loadMapData({ silent: true })]);
    updateMapSide();
    toast('success', 'Operación reiniciada', `${payload?.unidades?.length || 0} unidades y ${payload?.generadas || 0} emergencias.`);
  } catch (error) {
    toast('error', 'No se pudo reiniciar la operación', readableError(error));
  }
}

function readAuditFilters() {
  state.audit.filters = {
    tipo: String(document.querySelector('[data-field="audit-tipo"]')?.value || '').trim(),
    entidad: String(document.querySelector('[data-field="audit-entidad"]')?.value || '').trim(),
    entidadId: String(document.querySelector('[data-field="audit-id"]')?.value || '').trim(),
    q: String(document.querySelector('[data-field="audit-q"]')?.value || '').trim()
  };
}

async function applyAuditFilters() {
  readAuditFilters();
  state.audit.offset = 0;
  await loadAudit();
  repaint(renderAuditView(), false);
}

async function clearAuditFilters() {
  state.audit.filters = { tipo: '', entidad: '', entidadId: '', q: '' };
  state.audit.offset = 0;
  await loadAudit();
  repaint(renderAuditView(), false);
}

async function setSurveyRange(min, max) {
  state.surveys.range = { min, max };
  await loadSurveys({ range: { min, max } });
  repaint(renderSurveyView(), false);
}

async function deleteSurvey(id, calificacion) {
  const confirmed = await confirmDialog(
    'Eliminar encuesta',
    `<p>Se eliminará la encuesta <strong>${escapeHtml(id)}</strong> del árbol y de PostgreSQL.</p>`,
    'Eliminar',
    true
  );
  if (!confirmed) return;
  try {
    const url = appendQuery(`${endpointFor('encuestas')}/${encodeURIComponent(id)}`, 'calificacion', calificacion);
    await apiRequest(url, { method: 'DELETE', timeout: 20000 });
    await loadSurveys({ silent: true });
    repaint(renderSurveyView(), false);
    toast('success', 'Encuesta eliminada', `${id} salió del ABB.`);
  } catch (error) {
    toast('error', 'No se pudo eliminar la encuesta', readableError(error));
  }
}

async function regenerateSurveys() {
  try {
    await apiRequest(endpointFor('encuestasRegenerar'), {
      method: 'POST',
      body: { cantidad: 25 },
      timeout: 30000
    });
    await loadSurveys({ silent: true });
    repaint(renderSurveyView(), false);
    toast('success', 'Muestras generadas', 'Se regeneraron 25 encuestas en el ABB.');
  } catch (error) {
    toast('error', 'No se pudieron regenerar las encuestas', readableError(error));
  }
}

async function submitSurveyForm(form) {
  const data = new FormData(form);
  const payload = {
    telefonoUsuario: String(data.get('telefonoUsuario') || '').trim(),
    departamento: String(data.get('departamento') || 'bomberos'),
    calificacion: Number(data.get('calificacion') || 5),
    comentario: String(data.get('comentario') || '').trim()
  };
  if (!payload.telefonoUsuario) {
    toast('error', 'Falta el teléfono', 'Escribe un número de contacto para la encuesta.');
    return;
  }
  try {
    await apiRequest(endpointFor('encuestas'), { method: 'POST', body: payload, timeout: 20000 });
    await loadSurveys({ silent: true });
    repaint(renderSurveyView(), false);
    toast('success', 'Encuesta insertada', `${payload.calificacion}★ para ${departmentLabel(payload.departamento)}.`);
  } catch (error) {
    toast('error', 'No se pudo insertar la encuesta', readableError(error));
  }
}

async function warmupProvider() {
  if (state.warmup.loading) return;
  state.warmup.loading = true;
  if (activeRoute.name === 'estado') repaint(renderStatusView(), false);
  try {
    const url = appendQuery(endpointFor('calentar'), 'proveedor', state.config.provider);
    await apiRequest(url, {
      method: 'POST',
      body: { proveedor: state.config.provider },
      timeout: 90000
    });
    toast('success', 'Proveedor preparado', `El backend confirmó el calentamiento de ${state.config.provider}.`);
    state.warmup.loading = false;
    await refreshHealth();
    if (activeRoute.name === 'estado') repaint(renderStatusView(), false);
  } catch (error) {
    state.warmup.loading = false;
    if (activeRoute.name === 'estado') repaint(renderStatusView(), false);
    toast('error', 'No se pudo precalentar', readableError(error));
  }
}

async function refreshQueueData() {
  await loadQueues({ silent: Boolean(state.queues.data.length) });
  if (activeRoute.name === 'colas') repaint(renderColasView(), false);
}

async function refreshMapData() {
  await Promise.all([
    loadQueues({ silent: Boolean(state.queues.data.length) }),
    loadUnits({ silent: Boolean(state.units.data.length) }),
    loadSimulationState()
  ]);
  if (activeRoute.name === 'mapa') updateMapSide();
}

async function refreshDetailData(id) {
  await loadQueues({ silent: true });
  if (activeRoute.name !== 'detalle' || activeRoute.id !== id) return;
  const item = findQueueItem(id);
  if (item) repaint(renderDetailView(item), false);
  else if (state.lastAttended?.id === id && state.lastAttended.snapshot) repaint(renderAttendedDetail(state.lastAttended), false);
  else repaint(renderDetailMissing(id), false);
}

async function handleAction(action, element) {
  if (!action) return;
  if (action === 'refresh-health' || action === 'retry-health') {
    await refreshHealth({ manual: true });
    return;
  }
  if (action === 'warmup') {
    await warmupProvider();
    return;
  }
  if (action === 'retry-route') {
    await handleRoute();
    return;
  }
  if (action === 'intake-mode') {
    const mode = element.dataset.mode;
    if (!['texto', 'audio', 'microfono'].includes(mode) || state.intake.submitting) return;
    state.intake.mode = mode;
    state.intake.error = null;
    repaint(renderIngresoView(), false);
    return;
  }
  if (action === 'choose-file') {
    const input = document.getElementById('audio-file');
    if (input) input.click();
    return;
  }
  if (action === 'clear-media') {
    clearIntakeMedia();
    state.intake.error = null;
    if (activeRoute.name === 'ingreso') repaint(renderIngresoView(), false);
    return;
  }
  if (action === 'record-start') {
    await startRecording();
    return;
  }
  if (action === 'record-stop') {
    stopRecording();
    return;
  }
  if (action === 'record-cancel') {
    stopRecording({ discard: true });
    return;
  }
  if (action === 'retry-intake') {
    await submitIntake();
    return;
  }
  if (action === 'result-enqueue') {
    await enqueueDraft();
    return;
  }
  if (action === 'result-new') {
    startNewReport();
    return;
  }
  if (action === 'result-reuse') {
    editDraftInIntake();
    return;
  }
  if (action === 'result-copy') {
    try {
      await copyText(draftCopyText(state.draft || {}));
      toast('success', 'Informe copiado', 'El contenido está en el portapapeles.');
    } catch (error) {
      toast('error', 'No se pudo copiar', readableError(error));
    }
    return;
  }
  if (action === 'refresh-queues') {
    await refreshQueueData();
    return;
  }
  if (action === 'queue-dept') {
    const department = element.dataset.dept;
    if (!department) return;
    state.filters.queueDept = department;
    repaint(renderColasView(), false);
    return;
  }
  if (action === 'queue-all') {
    state.filters.queueDept = 'todas';
    repaint(renderColasView(), false);
    return;
  }
  if (action === 'queue-clear-filters') {
    state.filters.queueDept = 'todas';
    state.filters.queueSeverity = 'todas';
    state.filters.queueQuery = '';
    repaint(renderColasView(), false);
    return;
  }
  if (action === 'queue-open' || action === 'map-open') {
    const id = element.dataset.id;
    if (id) navigate(`#/detalle/${encodeURIComponent(id)}`);
    return;
  }
  if (action === 'queue-attend') {
    const item = findQueueItem(element.dataset.id);
    await promptAttend(item);
    return;
  }
  if (action === 'detail-attend') {
    const item = findQueueItem(element.dataset.id);
    await promptAttend(item, element.dataset.dept);
    return;
  }
  if (action === 'refresh-detail') {
    await refreshDetailData(element.dataset.id || activeRoute.id);
    return;
  }
  if (action === 'refresh-map') {
    await refreshMapData();
    return;
  }
  if (action === 'unit-info') {
    const unit = state.units.data.find((entry) => entry.id === element.dataset.id);
    openUnitDialog(unit);
    return;
  }
  if (action === 'auto-start') {
    await startAutomation();
    return;
  }
  if (action === 'auto-stop') {
    await stopAutomation();
    return;
  }
  if (action === 'auto-step') {
    await automationStep();
    return;
  }
  if (action === 'sim-start') {
    await startSimulation();
    return;
  }
  if (action === 'sim-stop') {
    await stopSimulation();
    return;
  }
  if (action === 'sim-step') {
    await simulationStep();
    return;
  }
  if (action === 'fleet-regenerate') {
    await regenerateFleet();
    return;
  }
  if (action === 'op-init') {
    await initializeOperation();
    return;
  }
  if (action === 'audit-refresh') {
    await loadAudit();
    repaint(renderAuditView(), false);
    return;
  }
  if (action === 'audit-filter') {
    await applyAuditFilters();
    return;
  }
  if (action === 'audit-clear') {
    await clearAuditFilters();
    return;
  }
  if (action === 'audit-page') {
    state.audit.offset = Math.max(0, Number(element.dataset.offset) || 0);
    await loadAudit();
    repaint(renderAuditView(), false);
    return;
  }
  if (action === 'audit-open') {
    const event = state.audit.data.find((entry) => String(entry.id) === String(element.dataset.id));
    openAuditDialog(event);
    return;
  }
  if (action === 'survey-refresh') {
    await loadSurveys();
    repaint(renderSurveyView(), false);
    return;
  }
  if (action === 'survey-regenerate') {
    await regenerateSurveys();
    return;
  }
  if (action === 'survey-range') {
    await setSurveyRange(Number(element.dataset.min) || 1, Number(element.dataset.max) || 5);
    return;
  }
  if (action === 'survey-delete') {
    await deleteSurvey(element.dataset.id, Number(element.dataset.calificacion) || 1);
    return;
  }
  if (action === 'config-test') {
    await testConfiguration();
    return;
  }
  if (action === 'config-reset') {
    await resetConfiguration();
    return;
  }
  if (action === 'config-add-unit') {
    await addUnitFromForm();
    return;
  }
  if (action === 'config-refresh-units') {
    await loadUnits();
    if (activeRoute.name === 'config') repaint(renderConfigView(), false);
    return;
  }
}

function handleClick(event) {
  const actionElement = event.target.closest('[data-action]');
  if (!actionElement) return;
  event.preventDefault();
  const action = actionElement.dataset.action;
  Promise.resolve(handleAction(action, actionElement)).catch((error) => {
    toast('error', 'Acción no completada', readableError(error));
  });
}

function handleSubmit(event) {
  if (event.target.id === 'intake-form') {
    event.preventDefault();
    submitIntake();
    return;
  }
  if (event.target.id === 'config-form') {
    event.preventDefault();
    handleConfigSubmit(event.target);
  }
  if (event.target.dataset.form === 'survey') {
    event.preventDefault();
    submitSurveyForm(event.target);
  }
}

function handleInput(event) {
  const field = event.target.dataset.field;
  if (!field) return;
  if (field === 'intake-text') {
    state.intake.text = event.target.value;
    const count = event.target.value.length;
    const counter = document.getElementById('char-count');
    if (counter) {
      counter.textContent = `${count} / ${MAX_TEXT}`;
      counter.classList.toggle('is-over', count >= MAX_TEXT);
    }
    return;
  }
  if (field === 'queue-search') {
    state.filters.queueQuery = event.target.value;
    updateQueueResults();
    return;
  }
}

function handleChange(event) {
  const target = event.target;
  if (target.id === 'audio-file') {
    acceptAudioFile(target.files?.[0]);
    target.value = '';
    return;
  }
  if (target.dataset.filter === 'queue-severity') {
    state.filters.queueSeverity = target.value;
    repaint(renderColasView(), false);
    return;
  }
  if (target.dataset.filter === 'map-severity') {
    state.filters.mapSeverity = target.value;
    updateMapSide();
    return;
  }
  if (target.dataset.filter === 'map-dept') {
    state.filters.mapDept = target.value;
    updateMapSide();
  }
  if (target.id === 'sim-interval') {
    state.simulation.interval = clamp(Number(target.value) || 15, 5, 3600);
  }
}

function handleKeydown(event) {
  const field = event.target?.dataset?.field || '';
  if (event.key === 'Enter' && field.startsWith('audit-')) {
    event.preventDefault();
    applyAuditFilters();
    return;
  }
  if ((event.ctrlKey || event.metaKey) && event.key === 'Enter' && event.target.id === 'intake-text') {
    event.preventDefault();
    const form = document.getElementById('intake-form');
    if (form) form.requestSubmit();
  }
}

function handleDragOver(event) {
  const dropzone = event.target.closest('[data-dropzone]');
  if (!dropzone) return;
  event.preventDefault();
  if (event.dataTransfer) event.dataTransfer.dropEffect = 'copy';
  dropzone.classList.add('is-dragover');
}

function handleDragLeave(event) {
  const dropzone = event.target.closest('[data-dropzone]');
  if (!dropzone) return;
  if (dropzone.contains(event.relatedTarget)) return;
  dropzone.classList.remove('is-dragover');
}

function handleDrop(event) {
  const dropzone = event.target.closest('[data-dropzone]');
  if (!dropzone) return;
  event.preventDefault();
  dropzone.classList.remove('is-dragover');
  const file = event.dataTransfer?.files?.[0];
  if (file) acceptAudioFile(file);
}

function bindEvents() {
  document.addEventListener('click', handleClick);
  document.addEventListener('submit', handleSubmit);
  document.addEventListener('input', handleInput);
  document.addEventListener('change', handleChange);
  document.addEventListener('keydown', handleKeydown);
  document.addEventListener('dragover', handleDragOver);
  document.addEventListener('dragleave', handleDragLeave);
  document.addEventListener('drop', handleDrop);
  window.addEventListener('hashchange', () => {
    handleRoute().catch((error) => {
      showView(renderFatalView('No se pudo navegar', readableError(error)), true);
    });
  });
  window.addEventListener('online', () => {
    updateChrome();
    toast('success', 'Conexión recuperada', 'El navegador volvió a estar en línea.');
    refreshHealth();
    if (activeRefresh && activeRoute.name !== 'estado') Promise.resolve(activeRefresh()).catch(() => {});
  });
  window.addEventListener('offline', () => {
    updateChrome();
    toast('warn', 'Conexión perdida', 'El navegador está sin conexión. Los datos visibles pueden estar desactualizados.');
  });
  document.addEventListener('visibilitychange', () => {
    if (!document.hidden && activeRefresh && !activeDialog) {
      Promise.resolve(activeRefresh()).catch(() => {});
    }
  });
  window.addEventListener('beforeunload', () => {
    if (recorderSession) {
      if (recorderSession.timer) clearInterval(recorderSession.timer);
      recorderSession.stream.getTracks().forEach((track) => track.stop());
      recorderSession = null;
    }
  });
}

function init() {
  if (!location.hash) history.replaceState(null, '', '#/estado');
  renderNav('estado');
  updateChrome();
  bindEvents();
  handleRoute().catch((error) => {
    showView(renderFatalView('No se pudo iniciar la aplicación', readableError(error)), true);
  });
  if (parseRoute().name !== 'estado') refreshHealth();
}

init();
