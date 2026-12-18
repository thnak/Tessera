# ADR index (fixture)

ADRs are [links](README.md) to decisions.

## Index

<!-- generated:adr-index:start -->
| ADR | Title | Status | Area |
|---|---|---|---|
| [ADR-001](ADR-001-first.md) | First fixture decision | Implemented | rendering |
| [ADR-002](ADR-002-second.md) | Second fixture decision | Accepted | compiler |
| [ADR-003](ADR-003-old.md) | Old fixture decision | Superseded | layout |
| [ADR-004](ADR-004-new.md) | New fixture decision | Accepted | layout |
| [ADR-005](ADR-005-split/README.md) | Split fixture decision | Implemented | app-framework |
<!-- generated:adr-index:end -->

## Dependency graph

<!-- generated:adr-graph:start -->
- **ADR-001** (rendering): amended by ADR-002; links ADR-002
- **ADR-002** (compiler): amends ADR-001; links ADR-003, ADR-004
- **ADR-003** (layout): superseded by ADR-004
- **ADR-004** (layout): supersedes ADR-003; links ADR-002
- **ADR-005** (app-framework): links ADR-001
<!-- generated:adr-graph:end -->
