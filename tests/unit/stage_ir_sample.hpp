// SPDX-License-Identifier: MIT

// The TSX the Stage IR tests share (ADR-126 slice 1): the lowering test, the evaluator hookup test,
// and the compiled-versus-evaluated differential test (codegen_stage_emit plus
// codegen_stage_runtime_tests) all compile this one source, so the three paths are compared on the
// same program.

#pragma once

namespace stage_ir_sample {

// A turntable: a light rig, a clock driven group (rotation reads the Stage clock and the `speed`
// state, a frame expression), a static box mesh with a prop bound label, and a tier gate.
inline constexpr const char* kTurntable =
    "export function Turntable({ title }: { title: string }) {\n"
    "  const clock = useStageClock();\n"
    "  const [speed, setSpeed] = useState<float>(0.4);\n"
    "  const [lift, setLift] = useState<int>(1);\n"
    "  return (\n"
    "    <View>\n"
    "      <Stage alt={title} description=\"A red box turning on a table\" minTier={0}\n"
    "             maxTier=\"high\" background=\"#101820\" className=\"scene\">\n"
    "        <HemisphereLight sky=\"#ffffff\" ground=\"#445566\" intensity={0.6} />\n"
    "        <DirectionalLight position={[5, 8, 3]} intensity={2} />\n"
    "        <Group name=\"turn\" position={[0, 0.5 + lift, 0]}\n"
    "               rotation={[0, clock.elapsed * speed, 0]} scale={[1, 1 + "
    "Math.sin(clock.elapsed) * 0.1, 1]}>\n"
    "          <Mesh name=\"box\" label=\"Box\">\n"
    "            <BoxGeometry size={[1, 1, 1]} />\n"
    "            <StandardMaterial color=\"#cc3333\" metalness={0.1} roughness={clock.frame > 30 ? "
    "0.2 : 0.5} />\n"
    "          </Mesh>\n"
    "        </Group>\n"
    "        <TierGate min={2}>\n"
    "          <Mesh name=\"orb\" position={[2, 0, 0]} visible={clock.elapsed > 1}>\n"
    "            <SphereGeometry radius={0.25} />\n"
    "            <LambertMaterial color=\"#33aa55\" />\n"
    "          </Mesh>\n"
    "        </TierGate>\n"
    "      </Stage>\n"
    "      <Button onClick={() => setSpeed(speed + 0.1)}><Text>Faster</Text></Button>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace stage_ir_sample
