#!/usr/bin/env python3
"""Servidor MCP (stdio, JSON-RPC 2.0) del cerebro fisico HexaTitan.
Idea de Didac (2026-12-21, fragmento con @mcp.tool), integrada por Muse
sobre el puente ya medido: en vez de reimplementar campo y MPC discreto,
expone las doce herramientas (2D medir y decidir, 3D prototipo fase 2) de hexatitan_tool.py (MPPI, incertidumbre,
validacion, lock) a cualquier cliente MCP (Claude Desktop, IDEs, etc.).

Sin dependencias: implementa initialize, tools/list y tools/call.
Uso:  python3 servidor_mcp.py   (habla por stdin/stdout, logs a stderr)
Autor: Didac."""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hexatitan_tool import HexaTitanTool  # noqa: E402

_tool = HexaTitanTool()
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       "tools.json"), encoding="utf-8") as f:
    _spec = json.load(f)


def _tools_mcp():
    out = []
    for t in _spec["tools"]:
        fn = t["function"]
        out.append({"name": fn["name"], "description": fn["description"],
                    "inputSchema": fn["parameters"]})
    return out


def _responder(mid, result):
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": mid,
                                 "result": result}) + "\n")
    sys.stdout.flush()


def main():
    for linea in sys.stdin:
        linea = linea.strip()
        if not linea:
            continue
        try:
            msg = json.loads(linea)
        except json.JSONDecodeError:
            continue
        metodo, mid = msg.get("method"), msg.get("id")
        if metodo == "initialize":
            _responder(mid, {
                "protocolVersion": "2024-11-05",
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "hexatitan-cerebro-fisico",
                               "version": "0.14.0", "author": "Didac"},
                "instructions": _spec["prompt_sistema"]})
        elif metodo == "notifications/initialized":
            continue
        elif metodo == "tools/list":
            _responder(mid, {"tools": _tools_mcp()})
        elif metodo == "tools/call":
            p = msg.get("params", {})
            resultado = _tool.ejecutar(p.get("name", ""),
                                       p.get("arguments") or {})
            _responder(mid, {"content": [{"type": "text",
                             "text": json.dumps(resultado,
                                                ensure_ascii=False)}],
                             "isError": "error" in resultado})
        elif mid is not None:
            sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": mid,
                "error": {"code": -32601,
                          "message": f"metodo no soportado: {metodo}"}}) + "\n")
            sys.stdout.flush()


if __name__ == "__main__":
    main()
