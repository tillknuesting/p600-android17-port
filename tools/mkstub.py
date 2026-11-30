import struct, gzip, os, subprocess, shutil
src="/home/dsh/android/lineage/out/target/product/n1awifi/boot.img"
d=open(src,"rb").read()
ks=struct.unpack("<I",d[8:12])[0]; rs=struct.unpack("<I",d[16:20])[0]; pg=struct.unpack("<I",d[36:40])[0]
koff=pg; roff=pg+((ks+pg-1)//pg)*pg
kernel=d[koff:koff+ks]; raw=gzip.decompress(d[roff:roff+rs])
work="/tmp/rdstub"; shutil.rmtree(work, ignore_errors=True); os.makedirs(work)
open("/tmp/rdstub.cpio","wb").write(raw)
subprocess.run("cd %s && cpio -idm < /tmp/rdstub.cpio" % work, shell=True, check=False, stderr=subprocess.DEVNULL)
os.rename(os.path.join(work,"init"), os.path.join(work,"init.real"))
shutil.copy("/tmp/stub", os.path.join(work,"init"))
os.chmod(os.path.join(work,"init"), 0o750); os.chmod(os.path.join(work,"init.real"), 0o750)
out=subprocess.run("cd %s && find . | cpio -o -H newc 2>/dev/null" % work, shell=True,
                   capture_output=True, check=True).stdout
gz=gzip.compress(out, 9)
hdr=bytearray(d[:pg]); struct.pack_into("<I",hdr,8,len(kernel)); struct.pack_into("<I",hdr,16,len(gz))
pad=lambda b: b+b"\x00"*((pg-len(b)%pg)%pg)
img=bytes(hdr)+pad(kernel)+pad(gz)+b"SEANDROIDENFORCE"
open("/home/dsh/boot_bcb2.img","wb").write(img)
print("image %d | fits8MB %s | stub=%d init.real=%d"
      % (len(img), len(img)<=8388608,
         os.path.getsize(os.path.join(work,"init")), os.path.getsize(os.path.join(work,"init.real"))))
