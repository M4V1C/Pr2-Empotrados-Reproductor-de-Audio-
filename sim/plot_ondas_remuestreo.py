# Dibuja los diagramas de tiempo de remuestreo_core y remuestreo_mm a partir de los CSV
# que escriben sim/tb_onda_remuestreo_*.v. Lo llama sim/run_ondas_remuestreo.sh.
import csv, matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
def leer(p): return list(csv.DictReader(open(p)))
def dibujar(rows, señales, titulo, salida, notas=None):
    n=len(rows); H=len(señales)
    fig,ax=plt.subplots(figsize=(max(11,n*0.62),0.62*H+1.4))
    for i,(nombre,tipo,f) in enumerate(señales):
        y0=(H-1-i)*1.0
        ax.text(-0.3,y0+0.3,nombre,ha='right',va='center',fontsize=9,family='monospace')
        vals=[f(r) for r in rows] if f else []
        if tipo=='clk':
            xs=[];ys=[]
            for c in range(n): xs+=[c,c,c+0.5,c+0.5,c+1]; ys+=[y0,y0+0.6,y0+0.6,y0,y0]
            ax.plot(xs,ys,color='#1f4e79',lw=1.2)
        elif tipo=='bit':
            xs=[];ys=[]
            for c,v in enumerate(vals):
                lv=y0+(0.6 if int(v) else 0.0); xs+= [c,c+1]; ys+=[lv,lv]
            ax.plot(xs,ys,color='#1f4e79',lw=1.6)
        else:
            c=0
            while c<n:
                d=c
                while d+1<n and vals[d+1]==vals[c]: d+=1
                v=vals[c]
                col='#dfe9f5' if v not in ('',None) else '#f2f2f2'
                ax.fill([c+0.08,c+0.18,d+0.92,d+1-0.08,d+0.92,c+0.18],[y0+0.3,y0+0.6,y0+0.6,y0+0.3,y0,y0],color=col,ec='#1f4e79',lw=1)
                if v not in ('',None): ax.text((c+d+1)/2,y0+0.3,str(v),ha='center',va='center',fontsize=8)
                c=d+1
    for c in range(n+1): ax.axvline(c,color='#cccccc',lw=0.5,zorder=0)
    for c in range(n): ax.text(c+0.5,H-0.15,str(c),ha='center',fontsize=7,color='#777777')
    if notas:
        for c,t in notas: ax.annotate(t,(c+0.5,-0.25),ha='center',va='top',fontsize=7.5,color='#a33')
    ax.set_xlim(-0.1,n); ax.set_ylim(-0.9 if notas else -0.3,H+0.05); ax.axis('off')
    ax.set_title(titulo,fontsize=11,loc='left')
    fig.tight_layout(); fig.savefig(salida,dpi=150); print('ok',salida)
q=lambda r:int(r['fase'])/2**24
core=leer('build/onda_core.csv')
dibujar(core,[
 ('clk','clk',None),
 ('in_valid','bit',lambda r:r['in_valid']),
 ('in_ready','bit',lambda r:r['in_ready']),
 ('in_data (L)','bus',lambda r:r['in_data']),
 ('x0 (L)','bus',lambda r:r['x0']),
 ('x1 (L)','bus',lambda r:r['x1']),
 ('fase (Q24)','bus',lambda r:f"{q(r):.3f}"),
 ('out_valid','bit',lambda r:r['out_valid']),
 ('out_ready','bit',lambda r:r['out_ready']),
 ('out_data (L)','bus',lambda r:r['out_data'] if r['out_valid']=='1' else ''),
],'remuestreo_core: 44,1 → 48 kHz (paso 0,91875), entrada en rampa, valid/ready intermitentes (Icarus Verilog)',
 '../docs/img/onda_remuestreo_core.png')
mm=leer('build/onda_mm.csv')
REG={'0':'-','1':'CTRL','2':'PASO','3':'ENTRADA','4':'SALIDA','5':'ESTADO'}
def wd(r):
    if r['write']!='1': return ''
    if r['address']=='2': return '0,91875'
    if r['address']=='1': return 'CLEAR'
    return r['writedata']
dibujar(mm,[
 ('clk','clk',None),
 ('avs_address','bus',lambda r:REG[r['address']]),
 ('avs_write','bit',lambda r:r['write']),
 ('avs_writedata (L)','bus',wd),
 ('avs_read','bit',lambda r:r['read']),
 ('avs_readdata (L)','bus',lambda r:(r['readdata'] if r['address']!='5' else 'b001') if r['read']=='1' else ''),
 ('in_ready','bit',lambda r:r['in_ready']),
 ('out_valid','bit',lambda r:r['out_valid']),
 ('fase (Q24)','bus',lambda r:f"{q(r):.3f}"),
 ('ERR','bit',lambda r:r['err']),
],'remuestreo_mm: secuencia del driver del Nios (PASO, CLEAR, ENTRADA/SALIDA según la fase) — waitrequest = 0, latencia 0',
 '../docs/img/onda_remuestreo_mm.png')
