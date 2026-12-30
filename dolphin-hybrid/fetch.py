import urllib.request as u,hashlib,shlex,pathlib,concurrent.futures,subprocess
def fetch(line):
 url,name,sz,digest=shlex.split(line)
 p=pathlib.Path("debs")/name
 for host in ['https://archive.ubuntu.com','https://tw.archive.ubuntu.com','http://tw.archive.ubuntu.com']:
  try:
   b=p.read_bytes() if p.exists() else u.urlopen(host+'/ubuntu/'+url.split('/ubuntu/')[1],timeout=12).read()
   assert hashlib.sha512(b).hexdigest()==digest.split(':')[1]
   p.write_bytes(b)
   subprocess.run(['dpkg-deb','-x',p,'deps'],check=True)
   return
  except Exception as e:err=e
 print(name,err)
with concurrent.futures.ThreadPoolExecutor(8) as pool:list(pool.map(fetch,open('debs/uris')))
