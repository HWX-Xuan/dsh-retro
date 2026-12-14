param(
  [ValidateSet('xp','2000')][string]$System='xp',
  [string]$Iso,
  [string]$VMwarePath=(Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\VMware, Inc.\VMware Workstation').InstallPath
)
$ErrorActionPreference='Stop'
$base=Join-Path $PSScriptRoot '..'
$dir=Join-Path $base "build\vm-$System"
$disk=Join-Path $dir 'system.vmdk'
$vmx=Join-Path $dir "dsh-$System.vmx"
$manager=Join-Path $VMwarePath 'vmware-vdiskmanager.exe'
if(Test-Path -LiteralPath $vmx){ throw 'VM already exists. Attach an ISO via VMware settings.' }
$cd='ide1:0.present = "FALSE"'
if($Iso){
  $file=(Get-Item -LiteralPath $Iso).FullName
  if($file -notmatch '\.iso$'){throw 'Expected an ISO file.'}
  $cd="ide1:0.present = ""TRUE""\nide1:0.deviceType = ""cdrom-image""\nide1:0.fileName = ""$file""".Replace('\n',[Environment]::NewLine)
}
$guest=if($System -eq 'xp'){'winxppro'}else{'win2000pro'}
[void](New-Item -ItemType Directory -Force -Path $dir)
Copy-Item -LiteralPath (Join-Path $base 'dist\dsh-winxp.flp') -Destination (Join-Path $dir 'client.flp')
if(Test-Path -LiteralPath $disk){ throw 'Disk exists. Choose an empty folder.' }
& $manager -c -s 8GB -a ide -t 0 $disk
if($LASTEXITCODE -ne 0){throw 'Virtual disk creation failed'}
$cfg=@"
.encoding = "UTF-8"
config.version = "8"
virtualHW.version = "10"
displayName = "dsh-winxp ($System)"
guestOS = "$guest"
firmware = "bios"
memsize = "512"
numvcpus = "1"
ide0:0.present = "TRUE"
ide0:0.fileName = "system.vmdk"
$cd
floppy0.present = "TRUE"
floppy0.startConnected = "FALSE"
floppy0.fileType = "file"
floppy0.fileName = "client.flp"
ethernet0.present = "TRUE"
ethernet0.virtualDev = "vlance"
ethernet0.connectionType = "hostonly"
ethernet0.startConnected = "FALSE"
isolation.tools.hgfs.disable = "TRUE"
isolation.tools.copy.disable = "TRUE"
isolation.tools.paste.disable = "TRUE"
bios.bootOrder = "cdrom,hdd,floppy"
"@
[IO.File]::WriteAllText($vmx,$cfg,[Text.UTF8Encoding]::new($false))
(Get-Item -LiteralPath $vmx).FullName
