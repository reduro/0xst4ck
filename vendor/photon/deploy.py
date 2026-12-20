import shutil
import os

files = ['luxon_server.exe', 'Loader.exe']
build_luxon = r'E:\photon\Loader\build\LuxonCore\Release\luxon_server.exe'
build_loader = r'E:\photon\Loader\build\Release\Loader.exe'

# copy to E:\photon\Loader
shutil.copy2(build_luxon, r'E:\photon\Loader\luxon_server.exe')
shutil.copy2(build_loader, r'E:\photon\Loader\Loader.exe')

# copy to ClemtoutLauncher tools
tools_photon = r'C:\Users\clemc\AppData\Local\Programs\ClemtoutLauncher\tools\photon'
if os.path.exists(tools_photon):
    shutil.copy2(build_luxon, os.path.join(tools_photon, 'luxon_server.exe'))
    shutil.copy2(build_loader, os.path.join(tools_photon, 'Loader.exe'))

print('Deployed successfully')
