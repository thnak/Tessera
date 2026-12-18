// SPDX-License-Identifier: MIT
//
// The Settings route, built from library components (Card, Stack, Heading, Divider, Switch,
// RadioGroup, Radio, Button) driving real things: the theme (the store's `dark` flag; main.cpp applies it with `AppHost::set_theme`), the language, the font
// scale (a class on the root that rescales the type tokens), the notebook new notes go to, and
// Export/Import of the whole library as a plain JSON file chosen through the ShellService picker
// (src/persistence.cpp). Each choice is persisted
// (src/persistence.cpp). The card rides in a real `<Scroll>` (not `overflow-y: auto`, which only
// clips in this engine): focusing or tabbing to a control scrolls it into view, so a window
// shorter than the card still reaches every row.

import { useService, useObservable } from "tessera";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Switch } from "tessera-ui/Switch";
import { RadioGroup } from "tessera-ui/RadioGroup";
import { Radio } from "tessera-ui/Radio";
import { Card } from "tessera-ui/Card";
import { Divider } from "tessera-ui/Divider";
import { Heading } from "tessera-ui/Heading";
import { Stack } from "tessera-ui/Stack";
import { Folder, Info } from "./note";
import { useNotesUi } from "./store";

export function SettingsPage() {
  const { t, i18n } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  const folders = useObservable(notes.folders);
  const dark = useNotesUi((s) => s.dark);
  const scale = useNotesUi((s) => s.scale);
  const setDark = useNotesUi((s) => s.setDark);
  const setLang = useNotesUi((s) => s.setLang);
  const setScale = useNotesUi((s) => s.setScale);
  return (
    <Scroll axis="y" className="s-page">
      <View className="s-card">
        <Card>
          <Stack gap="lg">
            <Heading level={1}>{t("settings.title")}</Heading>
            <Divider />
            <Stack>
              <Heading>{t("settings.appearance")}</Heading>
              <Switch
                label={t("settings.dark")}
                controlled={true}
                checked={dark}
                onToggle={() => setDark(!dark)}
              >
                <Text>{t("settings.dark")}</Text>
              </Switch>
              <RadioGroup label={t("settings.scale")}>
                <Radio
                  label={t("settings.scale_s")}
                  selected={scale === "s"}
                  onSelect={() => setScale("s")}
                >
                  <Text>{t("settings.scale_s")}</Text>
                </Radio>
                <Radio
                  label={t("settings.scale_m")}
                  selected={scale === "m"}
                  onSelect={() => setScale("m")}
                >
                  <Text>{t("settings.scale_m")}</Text>
                </Radio>
                <Radio
                  label={t("settings.scale_l")}
                  selected={scale === "l"}
                  onSelect={() => setScale("l")}
                >
                  <Text>{t("settings.scale_l")}</Text>
                </Radio>
              </RadioGroup>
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
            <Divider />
            <Stack>
              <Heading>{t("settings.default_notebook")}</Heading>
              <RadioGroup label={t("settings.default_notebook")}>
                {folders.map((f, i) => (
                  <Radio
                    key={f.id}
                    label={f.name}
                    selected={f.id === info.default_notebook}
                    onSelect={() => notes.set_default_notebook(i)}
                  >
                    <Text>{f.name}</Text>
                  </Radio>
                ))}
              </RadioGroup>
            </Stack>
            <Divider />
            <Stack>
              <Heading>{t("settings.data")}</Heading>
              <Text className="muted">{t("settings.data_hint")}</Text>
              <Text className="muted">{t("settings.data_hint2")}</Text>
              <View className="actions">
                <Button
                  label={t("settings.export")}
                  variant="secondary"
                  onPress={() => notes.export_notes()}
                >
                  <Text>{t("settings.export")}</Text>
                </Button>
                <Button
                  label={t("settings.import")}
                  variant="secondary"
                  onPress={() => notes.import_notes()}
                >
                  <Text>{t("settings.import")}</Text>
                </Button>
              </View>
            </Stack>
            <Divider />
            <Stack>
              <Heading>{t("settings.keys")}</Heading>
              <Text className="muted">{t("settings.keys_list")}</Text>
              <Text className="muted">{t("settings.keys_list2")}</Text>
            </Stack>
          </Stack>
        </Card>
      </View>
    </Scroll>
  );
}
