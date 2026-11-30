#!/usr/bin/env python3
"""
Sincroniza directorios de fondos de usuario en KDE Plasma 5/6 sin generar
paquetes KPlugin duplicados en ~/.local/share/wallpapers/wallhaven_*.
"""
import re
import shutil
import subprocess
from pathlib import Path


def update_kde():
    home = Path.home()
    share_wallpapers = home / ".local" / "share" / "wallpapers"

    # 1. Limpiar paquetes KPlugin antiguos que provocaban entradas duplicadas en Plasma 6
    removed_pkgs = 0
    if share_wallpapers.exists() and share_wallpapers.is_dir():
        for entry in share_wallpapers.iterdir():
            if entry.name.startswith("wallhaven_") and entry.is_dir() and not entry.is_symlink():
                try:
                    shutil.rmtree(entry)
                    removed_pkgs += 1
                except Exception:
                    pass
    if removed_pkgs > 0:
        print(f"Eliminados {removed_pkgs} paquetes duplicados heredados en {share_wallpapers}")

    # 2. Localizar fondos en directorios habituales del usuario
    candidate_dirs = [
        home / "Imágenes" / "Wallpapers",
        home / "Pictures" / "Wallpapers",
        home / "Wallpapers",
    ]

    found_images = []
    registered_dirs = set()

    for d in candidate_dirs:
        if d.exists() and d.is_dir():
            for ext in ("*.jpg", "*.jpeg", "*.png", "*.webp", "*.avif", "*.jxl"):
                for p in d.glob(ext):
                    if p.is_file():
                        found_images.append(p)
                        registered_dirs.add(str(d))

    print(f"Encontradas {len(found_images)} imágenes en {sorted(registered_dirs)}")

    # 3. Registrar rutas en ~/.config/plasma-org.kde.plasma.desktop-appletsrc
    appletsrc_path = home / ".config" / "plasma-org.kde.plasma.desktop-appletsrc"
    if appletsrc_path.exists() and found_images:
        with open(appletsrc_path, "r", encoding="utf-8", errors="ignore") as f:
            content = f.read()

        pattern = r"(\[Containments\]\[\d+\]\[Wallpaper\]\[org\.kde\.image\]\[General\][^\[]*)"

        def update_containment(match):
            block = match.group(1)
            lines = block.splitlines()

            slide_paths = []
            has_slide = False
            user_wallpapers = []
            has_users = False

            for line in lines:
                if line.startswith("SlidePaths="):
                    has_slide = True
                    slide_paths = [p.strip() for p in line.split("=", 1)[1].split(",") if p.strip()]
                elif line.startswith("usersWallpapers="):
                    has_users = True
                    user_wallpapers = [p.strip() for p in line.split("=", 1)[1].split(",") if p.strip()]

            for d in sorted(registered_dirs):
                d_slash = d.rstrip("/") + "/"
                if d_slash not in slide_paths and d not in slide_paths:
                    slide_paths.append(d_slash)

            for img in found_images:
                s_img = str(img.resolve())
                if s_img not in user_wallpapers:
                    user_wallpapers.append(s_img)

            new_lines = []
            for line in lines:
                if line.startswith("SlidePaths="):
                    new_lines.append(f"SlidePaths={','.join(slide_paths)}")
                elif line.startswith("usersWallpapers="):
                    new_lines.append(f"usersWallpapers={','.join(user_wallpapers)}")
                else:
                    new_lines.append(line)

            if not has_slide and slide_paths:
                new_lines.append(f"SlidePaths={','.join(slide_paths)}")
            if not has_users and user_wallpapers:
                new_lines.append(f"usersWallpapers={','.join(user_wallpapers)}")

            return "\n".join(new_lines)

        new_content = re.sub(pattern, update_containment, content)

        backup_path = appletsrc_path.with_suffix(".appletsrc.bak_wallfinder")
        try:
            with open(backup_path, "w", encoding="utf-8") as f:
                f.write(content)
            with open(appletsrc_path, "w", encoding="utf-8") as f:
                f.write(new_content)
            print("Configuración de Plasma desktop-appletsrc actualizada con éxito.")
        except Exception as e:
            print(f"Error escribiendo appletsrc: {e}")

    # 4. Refrescar sycoca de KDE 6 / 5 si existe
    for cmd in (["kbuildsycoca6", "--noincremental"], ["kbuildsycoca5", "--noincremental"]):
        try:
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
            if res.returncode == 0:
                print(f"Caché de configuración de KDE ({cmd[0]}) actualizada exitosamente.")
                break
        except Exception:
            pass

    print("¡Sincronización de fondos de KDE completada sin duplicados!")


if __name__ == "__main__":
    update_kde()
