// SCPT script records. Spec: spec/scripts.md §1.
// Only the header counts, the local variable names and the source text are decoded. The original
// compiled bytecode (SCDT) is deliberately kept opaque: scripts are compiled from SCTX by us.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <vector>

#include "ash/esm/EsmFile.h"

namespace ash::script {

struct ScriptRecord {
    std::string id;              // SCHD +0: record ID, 32 bytes NUL-padded (the key objects use in SCRI)
    uint32_t numShorts = 0;      // SCHD +32
    uint32_t numLongs = 0;       // SCHD +36
    uint32_t numFloats = 0;      // SCHD +40
    uint32_t dataSize = 0;       // SCHD +44: byte size of SCDT (O→V)
    uint32_t varTableSize = 0;   // SCHD +48: byte size of SCVR (O→V)
    std::vector<std::string> varNames;  // SCVR: NUL-separated names, shorts then longs then floats (V)
    uint32_t bytecodeSize = 0;   // actual SCDT payload size (contents not decoded)
    std::string source;          // SCTX, Windows-1252, CRLF line ends as stored
    uint16_t sourceFile = 0;     // index into the load order (set by WorldDatabase)
};

// Decodes one SCPT record. False if it is not a SCPT or SCHD is missing / short. Header-only so
// WorldDatabase needs no extra translation unit.
inline bool decodeScript(const esm::Record& r, ScriptRecord& out) {
    if (r.tag != esm::fourcc("SCPT")) return false;
    out = ScriptRecord{};
    bool haveHeader = false;
    for (const esm::Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case esm::fourcc("SCHD"): {
                if (s.data.size() < 52) return false;
                size_t n = 0;
                while (n < 32 && s.data[n] != 0) ++n;
                out.id.assign(reinterpret_cast<const char*>(s.data.data()), n);
                out.numShorts = s.get<uint32_t>(32);
                out.numLongs = s.get<uint32_t>(36);
                out.numFloats = s.get<uint32_t>(40);
                out.dataSize = s.get<uint32_t>(44);
                out.varTableSize = s.get<uint32_t>(48);
                haveHeader = true;
                break;
            }
            case esm::fourcc("SCVR"): {
                // NUL-terminated names back to back.
                std::string cur;
                for (uint8_t c : s.data) {
                    if (c == 0) {
                        out.varNames.push_back(std::move(cur));
                        cur.clear();
                    } else {
                        cur.push_back(char(c));
                    }
                }
                if (!cur.empty()) out.varNames.push_back(std::move(cur));
                break;
            }
            case esm::fourcc("SCDT"): out.bytecodeSize = uint32_t(s.data.size()); break;
            case esm::fourcc("SCTX"):
                out.source.assign(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                while (!out.source.empty() && out.source.back() == '\0') out.source.pop_back();
                break;
            default: break;
        }
    }
    return haveHeader;
}

}  // namespace ash::script
