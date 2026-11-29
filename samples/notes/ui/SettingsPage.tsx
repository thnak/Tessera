// SPDX-License-Identifier: MIT
//
// The Settings route, built from the same library components as samples/settings (Card, Stack,
// Heading, Divider, Switch, RadioGroup, Radio, Button, Spacer; imports resolve through the
// `packages` entry of tessera.json). samples/settings/SettingsPage.tsx is the page this one is cut
// from: a project cannot import a file outside its own source directories, so it is a copy, and
// here the controls drive the real things: the theme (`useThemeState`), the language
// (`i18n.changeLanguage`) and the persisted store.

import { useThemeState } from "tessera";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Switch } from "tessera-ui/Switch";
import { RadioGroup } from "tessera-ui/RadioGroup";
import { Radio } from "tessera-ui/Radio";
import { Card } from "tessera-ui/Card";
import { Divider } from "tessera-ui/Divider";
import { Heading } from "tessera-ui/Heading";
import { Spacer } from "tessera-ui/Spacer";
import { Stack } from "tessera-ui/Stack";
import { useNotesUi } from "./store";

export function SettingsPage() {
  const { t, i18n } = useTranslation();
  const [theme, setTheme] = useThemeState();
  const dark = useNotesUi((s) => s.dark);
  const setDark = useNotesUi((s) => s.setDark);
  const setLang = useNotesUi((s) => s.setLang);
  return (
    <View className="s-page">
      <Card>
        <Stack gap="md">
          <Heading level={1}>{t("settings.title")}</Heading>
          <Divider />
          <Stack>
            <Heading>{t("settings.appearance")}</Heading>
            <Switch
              label={t("settings.dark")}
              controlled={true}
              checked={dark}
              onToggle={() => {
                if (dark) {
                  setDark(false);
                  setTheme("instrument-light");
                } else {
                  setDark(true);
                  setTheme("instrument-dark");
                }
              }}
            >
              <Text>{t("settings.dark")}</Text>
            </Switch>
          </Stack>
          <Divider />
          <Stack>
            <Heading>{t("settings.language")}</Heading>
            <RadioGroup label={t("settings.language")}>
              <Radio
                label="English"
                selected={i18n.language === "en"}
                onSelect={() => {
                  setLang("en");
                  i18n.changeLanguage("en");
                }}
              >
                <Text>English</Text>
              </Radio>
              <Radio
                label="Tiếng Việt"
                selected={i18n.language === "vi"}
                onSelect={() => {
                  setLang("vi");
                  i18n.changeLanguage("vi");
                }}
              >
                <Text>Tiếng Việt</Text>
              </Radio>
            </RadioGroup>
          </Stack>
        </Stack>
      </Card>
    </View>
  );
}
