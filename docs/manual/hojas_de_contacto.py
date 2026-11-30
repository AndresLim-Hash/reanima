"""Control de calidad: junta varias páginas renderizadas (construir.py --revisar) en una sola imagen.

    python hojas_de_contacto.py "_construido/paginas/Reanima — Guía completa" 1 8 hoja.png
"""
import sys
from pathlib import Path
from PIL import Image
carpeta=Path(sys.argv[1]); paginas=sorted(carpeta.glob("*.png")); desde=int(sys.argv[2]); hasta=int(sys.argv[3]); out=sys.argv[4]
sel=paginas[desde-1:hasta]; ims=[Image.open(p) for p in sel]; w,h=ims[0].size; cols=4
rows=(len(ims)+cols-1)//cols; hoja=Image.new("RGB",(cols*w+(cols+1)*8,rows*h+(rows+1)*8),(120,120,120))
for i,im in enumerate(ims): hoja.paste(im,(8+(i%cols)*(w+8),8+(i//cols)*(h+8)))
hoja.save(out)
