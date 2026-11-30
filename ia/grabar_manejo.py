"""
GRABAR MANEJO  (datos para aprendizaje por imitación)
=====================================================
Manejan el carrito con el teclado y se guarda CADA FOTO junto con el comando.
Salida:  imitacion/<sesion>/img_00001.jpg  +  imitacion/<sesion>/datos.csv

Uso:
    python grabar_manejo.py --ip 172.20.10.3

Teclas (con la ventana del video seleccionada). El comando SE QUEDA hasta cambiarlo:
    W = recto                 S = detener
    A = curva suave izq       D = curva suave der
    Z = giro fuerte izq       C = giro fuerte der
    X = reversa (corta, no se graba)
    R = grabar ON/OFF          Q / ESC = salir (detiene el carrito)

Consejos: manejen PAREJO y con la línea al centro. Graben también RECUPERACIONES:
dejen que se cargue a un lado SIN grabar (R off), activen R y corrijan de regreso.
"""
import argparse
import csv
import os
import socket
import threading
import time

import cv2
import numpy as np

PUERTO = 4210
# comando -> (rueda_izq, rueda_der)
COMANDOS = {
    "RECTO": (150, 150),
    "SUAVE_IZQ": (110, 175),
    "SUAVE_DER": (175, 110),
    "FUERTE_IZQ": (0, 180),
    "FUERTE_DER": (180, 0),
    "DETENER": (0, 0),
    "REVERSA": (-140, -140),
}
TECLAS = {ord("w"): "RECTO", ord("a"): "SUAVE_IZQ", ord("d"): "SUAVE_DER",
          ord("z"): "FUERTE_IZQ", ord("c"): "FUERTE_DER", ord("s"): "DETENER",
          ord(" "): "DETENER", ord("x"): "REVERSA"}
FPS_GUARDADO = 10


class LectorVideo:
    def __init__(self, url):
        self.url = url
        self.cap = cv2.VideoCapture(url)
        self.cuadro, self.t = None, 0.0
        self.lock = threading.Lock()
        threading.Thread(target=self._leer, daemon=True).start()

    def _leer(self):
        while True:
            ok, f = self.cap.read()
            if not ok:
                time.sleep(0.5)
                self.cap.release()
                self.cap = cv2.VideoCapture(self.url)
                continue
            with self.lock:
                self.cuadro, self.t = f, time.time()

    def leer(self):
        with self.lock:
            return (None if self.cuadro is None else self.cuadro.copy()), self.t


def leer_clave():
    clave = os.environ.get("CLAVE_UDP")
    if not clave and os.path.exists(".env"):
        for linea in open(".env", encoding="utf-8"):
            linea = linea.strip()
            if linea.startswith("CLAVE_UDP="):
                clave = linea.split("=", 1)[1].strip()
    return clave or "visioncar7a"


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--ip", required=True)
    p.add_argument("--clave", default=None)
    a = p.parse_args()
    clave = a.clave or leer_clave()

    sesion = time.strftime("%Y%m%d_%H%M%S")
    carpeta = os.path.join("imitacion", sesion)
    os.makedirs(carpeta, exist_ok=True)
    f_csv = open(os.path.join(carpeta, "datos.csv"), "w", newline="", encoding="utf-8")
    w = csv.writer(f_csv)
    w.writerow(["archivo", "tiempo_s", "comando", "rueda_izq", "rueda_der", "edad_cuadro_ms"])

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    seq = [int(time.time()) % 100000 + 10]

    def enviar(izq, der):
        seq[0] += 1
        if izq == 0 and der == 0:
            msg = f"{clave};{seq[0]};DETENER"
        else:
            msg = f"{clave};{seq[0]};MOVER;{izq};{der}"
        sock.sendto(msg.encode(), (a.ip, PUERTO))

    video = LectorVideo(f"http://{a.ip}:81/stream")
    comando, grabando = "DETENER", False
    t0, t_envio, t_guardo, n = time.time(), 0.0, 0.0, 0
    t_reversa = 0.0
    print(f"Guardando en {carpeta}. R = grabar, Q = salir.")

    while True:
        frame, t_cuadro = video.leer()
        ahora = time.time()

        if comando == "REVERSA" and ahora - t_reversa > 0.4:
            comando = "DETENER"
        izq, der = COMANDOS[comando]
        if ahora - t_envio >= 0.1:            # mantiene vivo el fail-safe (500 ms)
            enviar(izq, der)
            t_envio = ahora

        if frame is not None:
            edad = (ahora - t_cuadro) * 1000
            if (grabando and comando not in ("DETENER", "REVERSA")
                    and ahora - t_guardo >= 1.0 / FPS_GUARDADO and edad < 300):
                n += 1
                nombre = f"img_{n:05d}.jpg"
                cv2.imwrite(os.path.join(carpeta, nombre), frame)
                w.writerow([nombre, f"{ahora - t0:.3f}", comando, izq, der, f"{edad:.0f}"])
                t_guardo = ahora
            vista = cv2.resize(frame, (640, 480))
        else:
            vista = np.zeros((480, 640, 3), np.uint8)
            cv2.putText(vista, "Esperando video...", (180, 240),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.8, (0, 0, 255), 2)

        color = (0, 0, 255) if grabando else (200, 200, 200)
        cv2.rectangle(vista, (0, 0), (640, 34), (20, 20, 20), -1)
        cv2.putText(vista, f"{'GRABANDO' if grabando else 'sin grabar'}  {n} fotos   {comando}",
                    (10, 24), cv2.FONT_HERSHEY_SIMPLEX, 0.65, color, 2)
        if grabando:
            cv2.circle(vista, (620, 17), 9, (0, 0, 255), -1)
        cv2.imshow("Grabar manejo", vista)

        k = cv2.waitKey(1) & 0xFF
        if k in (ord("q"), 27):
            break
        if k in TECLAS:
            comando = TECLAS[k]
            if comando == "REVERSA":
                t_reversa = ahora
        elif k == ord("r"):
            grabando = not grabando
            print("Grabación", "ON" if grabando else "OFF", f"({n} fotos)")

    for _ in range(5):
        enviar(0, 0)
        time.sleep(0.03)
    f_csv.close()
    cv2.destroyAllWindows()
    print(f"\nListo: {n} fotos en {carpeta}")


if __name__ == "__main__":
    main()
