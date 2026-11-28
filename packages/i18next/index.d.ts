// Typings of the i18next subset shim (docs/specs/store-i18n-shims-v1.md section 5).
// `@status supported`: lowered to the built-in LocaleService (#1046). Import by
// name (`import { t } from "i18next"`); the default import is outside the TSX subset.

/** @status supported. A literal key, read while rendering. */
export function t(key: string, values?: Record<string, string | number>): string;
/** @status supported. A handler or an effect. */
export function changeLanguage(language: string): void;
