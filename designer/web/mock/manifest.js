// SPDX-License-Identifier: MIT

// Reads the project's `ui/services.json` (docs/specs/services-manifest-v1.md) into the shape the mock host
// binds against: `{ interfaces: { <id>: { methods: [name] } } }`. A mock names its interface by the service
// **id** (studio-mock-services-v1 section 3), so the id is the key.
//
// This is the studio's read-only view, not the compiler's reader: it reports the manifest diagnostics that
// decide whether a mock can bind (syntax, version, duplicates, unknown keys) and ignores type spelling,
// which the compiler owns. Plain JavaScript with no DOM so the Node gate runs the same code.

const TOP_KEYS = new Set(['version', 'services']);
const SERVICE_KEYS = new Set(['id', 'name', 'cpp', 'methods', 'observables']);
const METHOD_KEYS = new Set(['name', 'params', 'returns']);

function diag(code, message, pointer) {
  return { code, message, severity: 'Error', file: 'ui/services.json', pointer };
}

function unknownKeys(object, allowed, pointer, out) {
  for (const key of Object.keys(object)) {
    if (!allowed.has(key)) {
      out.push(diag('TESSERA_SVC_MANIFEST_UNKNOWN_KEY', `Unknown key "${key}".`, `${pointer}/${key}`));
    }
  }
}

const isObject = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);

/**
 * @param {string} text the buffer of `ui/services.json`
 * @returns {{ manifest: { interfaces: Record<string, { methods: string[] }> } | null, diagnostics: object[] }}
 *   `manifest` is `null` when the file cannot be read at all (nothing is partly read).
 */
export function parseServiceManifest(text) {
  const diagnostics = [];
  let root;
  try {
    root = JSON.parse(text);
  } catch (error) {
    diagnostics.push(diag('TESSERA_SVC_MANIFEST_SYNTAX', `Not valid JSON: ${error.message}`, ''));
    return { manifest: null, diagnostics };
  }
  if (!isObject(root) || !Array.isArray(root.services) || typeof root.version !== 'number') {
    diagnostics.push(diag('TESSERA_SVC_MANIFEST_SYNTAX', 'Expected { "version": 1, "services": [...] }.', ''));
    return { manifest: null, diagnostics };
  }
  if (root.version !== 1) {
    diagnostics.push(diag('TESSERA_SVC_MANIFEST_VERSION', `Unsupported version ${root.version}; expected 1.`, '/version'));
    return { manifest: null, diagnostics };
  }
  unknownKeys(root, TOP_KEYS, '', diagnostics);

  const interfaces = {};
  const names = new Set();
  root.services.forEach((service, index) => {
    const at = `/services/${index}`;
    if (!isObject(service) || typeof service.id !== 'string' || typeof service.name !== 'string' || !Array.isArray(service.methods)) {
      diagnostics.push(diag('TESSERA_SVC_MANIFEST_SYNTAX', 'A service needs string id and name and a methods array.', at));
      return;
    }
    unknownKeys(service, SERVICE_KEYS, at, diagnostics);
    if (Object.hasOwn(interfaces, service.id) || names.has(service.name)) {
      diagnostics.push(diag('TESSERA_SVC_MANIFEST_DUPLICATE', `The service ${service.id} (${service.name}) is listed twice.`, at));
      return;
    }
    names.add(service.name);
    const methods = [];
    service.methods.forEach((method, methodIndex) => {
      const methodAt = `${at}/methods/${methodIndex}`;
      if (!isObject(method) || typeof method.name !== 'string') {
        diagnostics.push(diag('TESSERA_SVC_MANIFEST_SYNTAX', 'A method needs a string name.', methodAt));
        return;
      }
      unknownKeys(method, METHOD_KEYS, methodAt, diagnostics);
      if (methods.includes(method.name)) {
        diagnostics.push(diag('TESSERA_SVC_MANIFEST_DUPLICATE', `The method ${method.name} is listed twice.`, methodAt));
        return;
      }
      methods.push(method.name);
    });
    interfaces[service.id] = { methods };
  });
  return { manifest: { interfaces }, diagnostics };
}
