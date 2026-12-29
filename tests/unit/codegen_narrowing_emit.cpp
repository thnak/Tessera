// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_narrowing` runtime test (issue #1533): a TSX page that reads
// nullable records and scalars inside every guard form of jsx-subset-v1.md section 8.2. The
// generated headers must compile, and the runtime test checks what each form shows for a present
// and an absent value. See codegen_record_prop_pipeline.hpp for the arguments.

#include "codegen_record_prop_pipeline.hpp"

namespace {

constexpr const char* kTypes =
    "export type Address = { city: string };\n"
    "export type Pet = { name: string };\n"
    "export type User = { name: string; active: boolean; age: int; address?: Address;\n"
    "  nick?: string; pet?: Pet };\n";

constexpr const char* kCard = "import type { User } from \"./types\";\n"
                              "export function Card({ user }: { user: User }) {\n"
                              "  return <Text>{`card ${user.name}`}</Text>;\n"
                              "}\n";

// One line of output per form, so the test names the form that differs.
constexpr const char* kGuards =
    "import { Card } from \"./Card\";\n"
    "import type { User } from \"./types\";\n"
    "export function Guards({ user }: { user?: User }) {\n"
    "  return (\n"
    "    <View aria-label={user ? user.name : \"anon\"}>\n"
    "      {user && <Text>{`and ${user.name}`}</Text>}\n"
    "      {user ? <Text>{`tern ${user.name}`}</Text> : <Text>tern none</Text>}\n"
    "      {user && user.active && <Text>{`chain ${user.name}`}</Text>}\n"
    "      <Text>{user && user.name}</Text>\n"
    "      <Text>{user ? user.name : \"anon\"}</Text>\n"
    "      {!user ? <Text>not none</Text> : <Text>{`not ${user.name}`}</Text>}\n"
    "      {user !== null && <Text>{`strict ${user.name}`}</Text>}\n"
    "      {user != null && <Text>{`loose ${user.name}`}</Text>}\n"
    "      {user !== undefined && <Text>{`undef ${user.name}`}</Text>}\n"
    "      {user === null ? <Text>null none</Text> : <Text>{`null ${user.name}`}</Text>}\n"
    "      {!(user === null || user.name === \"\") && <Text>{`or ${user.name}`}</Text>}\n"
    "      {user?.address && <Text>{`chainq ${user.address.city}`}</Text>}\n"
    "      {user && user.address && <Text>{`nested ${user.address.city}`}</Text>}\n"
    "      {user?.nick && <Text>{`nick ${user.nick}`}</Text>}\n"
    "      {user?.pet ? <Text>{`pet ${user.pet.name}`}</Text> : <Text>pet none</Text>}\n"
    "      {user && <Card user={user} />}\n"
    "      <View aria-label={user && user.name} />\n"
    "      <Button disabled={user && !user.active}>Go</Button>\n"
    "      <View aria-label={user?.pet ? user.pet.name : `${user?.name ?? \"none\"}`} />\n"
    "    </View>\n"
    "  );\n"
    "}\n";

constexpr const char* kEarly = "import type { User } from \"./types\";\n"
                               "export function Early({ user }: { user?: User }) {\n"
                               "  if (!user) return <Text>early none</Text>;\n"
                               "  const label = user.name;\n"
                               "  return <Text>{`early ${label}`}</Text>;\n"
                               "}\n";

// Nullable state: a record, a string, a number, a boolean and a list of records with a nullable
// member, plus handlers that read them under their own checks.
constexpr const char* kLive =
    "import { useEffect, useMemo, useState } from \"react\";\n"
    "import { Card } from \"./Card\";\n"
    "import type { User } from \"./types\";\n"
    "export function Live({ users }: { users: User[] }) {\n"
    "  const [who, setWho] = useState<User | null>(null);\n"
    "  const [nick, setNick] = useState<string | null>(null);\n"
    "  const [count, setCount] = useState<int | null>(null);\n"
    "  const [flag, setFlag] = useState<boolean | null>(null);\n"
    "  const [seen, setSeen] = useState<string>(\"-\");\n"
    "  const [last, setLast] = useState<string>(\"-\");\n"
    "  const title = useMemo(() => (who ? who.name : \"nobody\"), [who]);\n"
    "  useEffect(() => { if (who) { setLast(who.name); } }, [who]);\n"
    "  return (\n"
    "    <View>\n"
    "      <View onClick={() => { if (who) { setSeen(who.name); } }}/>\n"
    "      <View onClick={() => { if (!who) return; setSeen(`early ${who.name}`); }}/>\n"
    "      <View onClick={() => { who && setSeen(who.name); }}/>\n"
    "      {who && <View onClick={() => setSeen(`render ${who.name}`)}/>}\n"
    "      <View onClick={() => { if (who) { setWho({ ...who, age: who.age + 1 }); } }}/>\n"
    "      <View onClick={() => { who ? setSeen(`age ${who.age}`) : setSeen(\"gone\"); }}/>\n"
    "      <Text>{`${title} ${last}`}</Text>\n"
    "      <Text>{seen}</Text>\n"
    "      {who && <Text>{who.name}</Text>}\n"
    "      {who && <Card user={who} />}\n"
    "      {nick && <Text>{`nick ${nick}`}</Text>}\n"
    "      <Text>{nick || \"no nick\"}</Text>\n"
    "      <Text>{nick ? nick : \"empty nick\"}</Text>\n"
    "      {count && <Text>{`count ${count}`}</Text>}\n"
    "      {flag && <Text>flag on</Text>}\n"
    "      {!flag && <Text>flag off</Text>}\n"
    "      {users.map(u => (\n"
    "        <View key={u.name}>{u.pet && <Text>{`owns ${u.pet.name}`}</Text>}</View>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project(
        {SourceFile{"ui/types.ts", kTypes}, SourceFile{"ui/Card.tsx", kCard},
         SourceFile{"ui/Guards.tsx", kGuards}, SourceFile{"ui/Early.tsx", kEarly},
         SourceFile{"ui/Live.tsx", kLive}},
        argc, argv);
}
