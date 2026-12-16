"""Emit a standalone test TU from the actual game methods. No game binary or SQL.
From the repository root: python tools/db/item-refusal-test.py > /tmp/a60.cpp
c++ -std=c++20 -I server-src/src /tmp/a60.cpp -o /tmp/a60 && /tmp/a60
"""
from pathlib import Path

game = Path(__file__).resolve().parents[2] / "server-src/src/game"


def span(file, start, end):
    # Preserve non-UTF8 upstream comments; C++ identifiers here are ASCII.
    source = (game / file).read_bytes().decode("ascii", "replace").replace("\r\n", "\n")
    first = source.index(start)
    return source[first:source.index(end, first + len(start))]


def method(file, name):
    return span(file, name, "\n}") + "\n}\n"


tables = "../common/tables.h"
layout = span(tables, "typedef struct TPlayerItemAttribute", "} TPlayerItem;") + "} TPlayerItem;\n"
layout += span(tables, "typedef struct SSafeboxTable", "} TSafeboxTable;") + "} TSafeboxTable;\n"
storage = span("../db/ClientManager.cpp", "pi->pSafebox->wItemCount = static_cast", "\n\n\t\tdelete pi;")
manager = "item_manager.cpp"
body = "".join([
    method(manager, "void ITEM_MANAGER::" + name + "(")
    for name in ("DelayedSave", "FlushDelayedSave", "SaveSingleItem", "GracefulShutdown", "Update")
])
body += method(manager, "bool ITEM_MANAGER::DiscardDelayedSave(")
body += method("../db/ClientManager.cpp", "static std::string RefusedItemCore(")
body += method("../db/ClientManager.cpp", "void CClientManager::QUERY_ITEM_CREATE(")
body += method("../db/ClientManager.cpp", "bool CClientManager::IsRefusedItemID(")
body += method("../db/ClientManagerPlayer.cpp", "void CClientManager::SendItemLoad(")
dispatch = span("../db/ClientManager.cpp", "case GD::ITEM_SAVE:", "case GD::ITEM_FLUSH:")
body += method("input_db.cpp", "int CInputDB::HandleItemIDRefused(")
body += method("input_db.cpp", "static const TSafeboxTable* CheckedStorageLoad(")
body += method("item.cpp", "void CItem::Save()")
body += method("item.cpp", "void CItem::StopTimerBasedOnWearExpireEvent()")
# Only the packet-emitting part of DestroyItem; no real world or allocator in this test.
body += "void ITEM_MANAGER::DestroyPacket(LPITEM item) {\n" + span(
    manager, "DWORD dwID = item->GetID();\n\tsys_log(2, \"ITEM_DESTROY", "\n\tif (dwID)\n") + "}\n"
# Run the allocation and registration decisions without constructing a world object.
allocation = span(manager, "const bool needsID =", "\n\t//")
registration = span(manager, "do\n\t{\n\t\tif (++m_dwVIDCount", "\n\tif (item->GetID()")
state = span("item.h", "bool\t\tm_bSkipSave;", "bool\t\tm_isLocked;")
api = span("item.h", "void\t\tSetSkipSave(", "bool\t\tIsOwnership(")
reset = span("item.cpp", "m_bSkipSave = false;", "m_dwLastOwnerPID = 0;")
fixture = Path(__file__).with_name("item-refusal-test.cpp.in").read_text(encoding="utf8")
print(fixture.replace("@LAYOUT@", layout).replace("@STORAGE@", storage)
      .replace("@STATE@", state).replace("@API@", api).replace("@RESET@", reset)
      .replace("@ALLOCATION@", allocation).replace("@REGISTRATION@", registration)
      .replace("@DISPATCH@", dispatch).replace("@METHODS@", body).encode("ascii", "replace").decode("ascii"))
