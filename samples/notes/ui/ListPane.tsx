// SPDX-License-Identifier: MIT
//
// The middle pane, shared by every list view: a notebook (sorted, filtered by tag or pinned),
// the trash and the search results. The rows are the service's `rows` observable in a VirtualList.
//
// A row is a ListRow component (ui/ListRow.tsx): its lead calls check_id and the rest pick_id with the row's id, and the host realizes the VirtualList window itself. The keyboard drives the same cursor (the
// chords are declared on the root, ui/App.tsx).

import { useService, useObservable } from "tessera";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Chip } from "tessera-ui/Chip";
import { Heading } from "tessera-ui/Heading";
import { Spacer } from "tessera-ui/Spacer";
import { ListRow } from "./ListRow";
import { Row, Folder, Info } from "./note";

export function ListPane() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  const rows = useObservable(notes.rows);
  const folders = useObservable(notes.folders);
  const shown = useObservable(notes.shown);
  const checked = useObservable(notes.checked_count);
  const trash = useObservable(notes.trash);
  const more = useObservable(notes.more);
  return (
    <View className={`listpane ${info.editing ? "pane-hidden-narrow" : "pane-shown"}`}>
      <View className="list-head">
        {info.view === "notebook" && info.heading === "" && (
          <Heading level={2}>{t("list.all")}</Heading>
        )}
        {info.view === "notebook" && info.heading !== "" && (
          <Heading level={2}><Text>{info.heading}</Text></Heading>
        )}
        {info.view === "trash" && <Heading level={2}>{t("list.trash")}</Heading>}
        {info.view === "search" && <Heading level={2}><Text>{t("list.results")}</Text></Heading>}
        {info.view === "search" && <Text className="query">{info.query}</Text>}
        {info.view === "settings" && <Heading level={2}>{t("nav.settings")}</Heading>}
        <Spacer />
        <Text className="muted">{t("list.shown", { count: shown })}</Text>
      </View>
      {info.view === "notebook" && (
        <View className="tools">
          <Chip
            label={t("sort.updated")}
            selected={info.sort === "updated"}
            onToggle={() => notes.sort_by("updated")}
          >
            <Text>{t("sort.updated")}</Text>
          </Chip>
          <Chip
            label={t("sort.created")}
            selected={info.sort === "created"}
            onToggle={() => notes.sort_by("created")}
          >
            <Text>{t("sort.created")}</Text>
          </Chip>
          <Chip
            label={t("sort.title")}
            selected={info.sort === "title"}
            onToggle={() => notes.sort_by("title")}
          >
            <Text>{t("sort.title")}</Text>
          </Chip>
          <Spacer />
          <Chip
            label={t("filter.pinned")}
            selected={info.pinned_only}
            onToggle={() => notes.toggle_pinned_filter()}
          >
            <Text>{t("filter.pinned")}</Text>
          </Chip>
          {info.tag !== "" && (
            <Chip
              label={t("filter.clear_tag")}
              selected={true}
              removable={true}
              removeLabel={t("filter.clear_tag")}
              onToggle={() => notes.clear_tag()}
              onRemove={() => notes.clear_tag()}
            >
              <Text>{info.tag}</Text>
            </Chip>
          )}
        </View>
      )}
      {info.view === "trash" && (
        <View className="tools">
          <Button
            label={t("trash.restore")}
            size="sm"
            variant="secondary"
            disabled={info.shown === 0}
            onPress={() => notes.restore()}
          >
            <Text>{t("trash.restore")}</Text>
          </Button>
          <Button
            label={t("trash.purge")}
            size="sm"
            variant="danger"
            disabled={info.shown === 0}
            onPress={() => notes.ask("purge")}
          >
            <Text>{t("trash.purge")}</Text>
          </Button>
          <Spacer />
          <Button
            label={t("trash.empty")}
            size="sm"
            variant="ghost"
            disabled={info.shown === 0}
            onPress={() => notes.ask("empty_trash")}
          >
            <Text>{t("trash.empty")}</Text>
          </Button>
        </View>
      )}
      {info.checked > 0 && info.view === "notebook" && (
        <View className="bulk" role="toolbar" aria-label={t("bulk.label")}>
          <Text className="bulk-count">{t("bulk.selected", { count: checked })}</Text>
          <Button
            label={t("bulk.pin")}
            size="sm"
            variant="secondary"
            onPress={() => notes.bulk_pin()}
          >
            <Text>{t("bulk.pin")}</Text>
          </Button>
          <Button
            label={t("bulk.trash")}
            size="sm"
            variant="danger"
            onPress={() => notes.bulk_trash()}
          >
            <Text>{t("bulk.trash")}</Text>
          </Button>
          <Text className="muted">{t("bulk.move")}</Text>
          {folders.map((f, i) => (
            <Button
              key={f.id}
              label={f.name}
              size="sm"
              variant="ghost"
              onPress={() => notes.bulk_move(i)}
            >
              <Text>{f.name}</Text>
            </Button>
          ))}
          <Button
            label={t("bulk.clear")}
            size="sm"
            variant="ghost"
            onPress={() => notes.clear_checks()}
          >
            <Text>{t("bulk.clear")}</Text>
          </Button>
        </View>
      )}
      {info.confirm !== "" && (
        <View className="confirm" role="status" aria-label={t("confirm.label")}>
          {info.confirm === "empty_trash" && (
            <Text>{t("confirm.empty_trash", { count: trash })}</Text>
          )}
          {info.confirm === "purge" && <Text>{t("confirm.purge")}</Text>}
          {info.confirm === "delete_notebook" && <Text>{t("confirm.delete_notebook")}</Text>}
          <View className="confirm-actions">
            <Button
              label={t("confirm.ok")}
              size="sm"
              variant="danger"
              onPress={() => notes.confirm()}
            >
              <Text>{t("confirm.ok")}</Text>
            </Button>
            <Button
              label={t("confirm.cancel")}
              size="sm"
              variant="ghost"
              onPress={() => notes.cancel()}
            >
              <Text>{t("confirm.cancel")}</Text>
            </Button>
          </View>
        </View>
      )}
      {info.shown === 0 && info.first_run && info.view === "notebook" && (
        <View className="hint" role="status" aria-label={t("list.welcome")}>
          <Heading level={3}>{t("list.welcome")}</Heading>
          <Text className="muted">{t("list.empty")}</Text>
          <Button label={t("list.new")} onPress={() => notes.new_note()}>
            <Text>{t("list.new")}</Text>
          </Button>
        </View>
      )}
      {info.shown === 0 && !info.first_run && info.view === "notebook" && (
        <Text className="empty">{t("list.none")}</Text>
      )}
      {info.shown === 0 && info.view === "search" && (
        <Text className="empty">{t("list.no_results")}</Text>
      )}
      {info.more > 0 && <Text className="muted">{t("list.more", { count: more })}</Text>}
      {info.shown === 0 && info.view === "trash" && (
        <Text className="empty">{t("trash.none")}</Text>
      )}
      <VirtualList className="rows" role="list" aria-label={t("list.label")} itemSize={64} gap={4}>
        {rows.map((r) => (
          <ListRow
            key={r.id}
            rowId={r.id}
            mark={r.mark}
            check={r.check}
            pin={r.pin}
            title={r.title}
            tpre={r.tpre}
            thit={r.thit}
            tpost={r.tpost}
            snippet={r.snippet}
            pre={r.pre}
            hit={r.hit}
            post={r.post}
            tags={r.tags}
            updated={r.updated}
            onPick={(id: int) => notes.pick_id(id)}
            onCheck={(id: int) => notes.check_id(id)}
          />
        ))}
      </VirtualList>
    </View>
  );
}
