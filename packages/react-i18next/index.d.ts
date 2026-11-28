// Typings of the react-i18next subset shim (docs/specs/store-i18n-shims-v1.md section 5).
// `@status supported`: lowered to the built-in LocaleService (#1046).

export type TFunction = (key: string, values?: Record<string, string | number>) => string;

/** @status supported. Once per component, as `const { t } = useTranslation();`. */
export function useTranslation(): { t: TFunction };
