#!/usr/bin/env python3
"""Restaura los binarios de HexaTitan desde base64 verificando SHA256.
Autor: Diego Escriba Vizcarro. Licencia Apache-2.0.

Algunos .b64 grandes viajan partidos en trozos .b64.part01, .part02, ...
(limite de tamano por subida); aqui se concatenan en orden."""
import base64, hashlib, json, pathlib, sys
root = pathlib.Path(__file__).resolve().parent.parent
man = json.loads((root/"herramientas"/"binarios.json").read_text())
for e in man:
    b64 = root/(e["path"]+".b64")
    if b64.exists():
        texto = b64.read_text()
    else:
        partes = sorted(root.glob(e["path"]+".b64.part*"))
        if not partes:
            sys.exit(f"faltan los datos base64 de: {e['path']}")
        texto = "".join(p.read_text() for p in partes)
    data = base64.b64decode(texto)
    if len(data) != e["bytes"] or hashlib.sha256(data).hexdigest() != e["sha256"]:
        sys.exit(f"huella no coincide: {e['path']}")
    destino = root/e["path"]
    destino.parent.mkdir(parents=True, exist_ok=True)
    destino.write_bytes(data)
    print("ok", e["path"])
print(f"{len(man)} binarios restaurados y verificados")
