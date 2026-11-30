#!/bin/bash
# Atajo de: python3 ejecutar.py [prueba|auto|nube]
[ $# -eq 0 ] && set -- prueba
exec python3 "$(dirname "$0")/ejecutar.py" "$@"
