"""
ejecutar.py
-----------
Un solo comando para preparar y abrir la IA (Windows, Mac y Linux).
El modelo ya viene entrenado (modelo/best_v2.pt): no hace falta entrenar.

    python ejecutar.py instalar    1) una vez, CON internet (unos 2 GB libres)
    python ejecutar.py prueba      2) en la red del carrito: video + IA, sin mover las ruedas
    python ejecutar.py auto        3) la IA maneja: ¡el carrito SE MUEVE!
    python ejecutar.py nube        como auto, y además usa la API (necesita internet y TOKEN_CARRITO)

En Mac y Linux puede ser "python3" en lugar de "python".
Después del modo se pueden poner más opciones de main.py, por ejemplo:
    python ejecutar.py prueba --webcam

El entorno se crea en ~/.venvs/visioncar, FUERA de la carpeta del sketch de
Arduino (se puede cambiar con la variable VISIONCAR_VENV).
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

IA = Path(__file__).resolve().parent
ENTORNO = Path(os.environ.get("VISIONCAR_VENV") or Path.home() / ".venvs" / "visioncar").expanduser()
WINDOWS = os.name == "nt"
PYTHON_ENTORNO = ENTORNO / ("Scripts/python.exe" if WINDOWS else "bin/python")
VERSIONES = ("3.12", "3.11", "3.13")     # versiones de Python que se usan para el entorno
MINIMO_MB = 1800                          # la instalación usa unos 1400 MB como máximo (medido en Mac)
MODULOS = ("cv2", "numpy", "torch", "torchvision", "ultralytics", "matplotlib")
MODOS = {
    "prueba": (["--sin-motores", "--sin-nube"], "MODO PRUEBA: las ruedas no se mueven."),
    "auto": (["--sin-nube"], "MODO AUTO: el carrito SE VA A MOVER. ESPACIO = paro, Q = salir."),
    "nube": ([], "MODO AUTO + NUBE: el carrito SE VA A MOVER. ESPACIO = paro, Q = salir."),
}


def buscar_python():
    """Devuelve el comando de un Python compatible, o None si no hay."""
    if "%d.%d" % sys.version_info[:2] in VERSIONES:
        return [sys.executable]
    for version in VERSIONES:
        if WINDOWS:
            comando = ["py", "-" + version]
        else:
            comando = ["python" + version]
        if shutil.which(comando[0]) is None:
            continue
        if subprocess.run(comando + ["-c", ""], capture_output=True).returncode == 0:
            return comando
    return None


def faltantes():
    """Módulos que faltan en el entorno (todos, si el entorno no existe)."""
    if not PYTHON_ENTORNO.exists():
        return list(MODULOS)
    codigo = ("import importlib.util as u, sys; "
              "print(' '.join(m for m in sys.argv[1:] if u.find_spec(m) is None))")
    r = subprocess.run([str(PYTHON_ENTORNO), "-c", codigo, *MODULOS], capture_output=True, text=True)
    return r.stdout.split() if r.returncode == 0 else list(MODULOS)


def crear_env():
    """Crea .env con la clave de fábrica. Si ya existe, no lo toca."""
    try:
        descriptor = os.open(IA / ".env", os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        return
    with os.fdopen(descriptor, "w", encoding="utf-8") as archivo:
        archivo.write("CLAVE_UDP=visioncar7a\nTOKEN_CARRITO=\n")
    print("Se creó ia/.env con la clave de fábrica. Si la cambiaste en la página, cámbiala también ahí.")


def instalar():
    if not faltantes():
        print(f"El entorno ya está listo: {ENTORNO}")
        crear_env()
        return
    if not PYTHON_ENTORNO.exists() and (python := buscar_python()) is None:
        raise SystemExit("Instala Python 3.12 (python.org) y vuelve a intentar.")
    ENTORNO.parent.mkdir(parents=True, exist_ok=True)
    libres = shutil.disk_usage(ENTORNO.parent).free // (1024 * 1024)
    if libres < MINIMO_MB:
        raise SystemExit(f"Solo hay {libres} MB libres y se necesitan {MINIMO_MB} MB. Libera espacio.")
    try:
        if not PYTHON_ENTORNO.exists():
            print(f"Creando el entorno en {ENTORNO} ...")
            subprocess.run(python + ["-m", "venv", str(ENTORNO)], check=True)
        print("Instalando la IA (puede tardar varios minutos)...")
        subprocess.run([str(PYTHON_ENTORNO), "-m", "pip", "install", "--no-cache-dir",
                        "-r", str(IA / "requirements.txt")], check=True)
    except subprocess.CalledProcessError:
        raise SystemExit("No se pudo instalar. Revisa el error de arriba y que tengas internet "
                         "(la red del carrito NO tiene).") from None
    if faltan := faltantes():
        raise SystemExit("La instalación quedó incompleta. Falta: " + ", ".join(faltan))
    crear_env()
    print("Listo. Conéctate a la red del carrito y usa:  python ejecutar.py prueba")


def abrir(modo, extras):
    if faltan := faltantes():
        raise SystemExit("Falta instalar: " + ", ".join(faltan) +
                         "\nCon internet, usa:  python ejecutar.py instalar")
    if not any((IA / "modelo" / m).is_file() for m in ("best_v2.pt", "best.pt")):
        raise SystemExit("Falta el modelo entrenado (ia/modelo/best_v2.pt). Descarga otra vez el repositorio.")
    crear_env()
    if modo == "nube":
        from configuracion import cargar_env
        cargar_env(str(IA / ".env"))
        if not os.getenv("TOKEN_CARRITO", "").strip():
            raise SystemExit("Falta TOKEN_CARRITO en ia/.env")

    opciones, aviso = MODOS[modo]
    print(aviso, flush=True)
    # Sin internet: que Ultralytics no intente conectarse ni instalar nada
    entorno = {**os.environ, "YOLO_OFFLINE": "true", "YOLO_AUTOINSTALL": "false"}
    comando = [str(PYTHON_ENTORNO), "main.py", *opciones, *extras]
    os.chdir(IA)                         # main.py usa rutas relativas (config.json, modelo/...)
    if not WINDOWS:
        os.execve(comando[0], comando, entorno)
    proceso = subprocess.Popen(comando, env=entorno)
    while True:
        try:
            raise SystemExit(proceso.wait())
        except KeyboardInterrupt:
            pass                         # main.py también recibe Ctrl+C: se espera a que mande DETENER


def main():
    modo, extras = (sys.argv[1], sys.argv[2:]) if len(sys.argv) > 1 else ("ayuda", [])
    if modo == "instalar" and not extras:
        instalar()
    elif modo in MODOS:
        abrir(modo, extras)
    else:
        print(__doc__.strip())
        raise SystemExit(0 if modo in ("ayuda", "-h", "--help") else 1)


if __name__ == "__main__":
    main()
