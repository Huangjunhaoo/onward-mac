from pathlib import Path
import shlex, subprocess, sys
here=Path(__file__).resolve().parent
build=here.parent/'build'
settings=(build/'CMakeFiles/Onward.dir/flags.make').read_text().splitlines()
flags=[arg for line in settings if line.startswith(('CXX_DEFINES =','CXX_INCLUDES =','CXX_FLAGS =')) for arg in shlex.split(line.split(' = ',1)[1])]
link=shlex.split((build/'CMakeFiles/Onward_Standalone.dir/link.txt').read_text())
start=next(i for i,arg in enumerate(link) if arg.endswith('SharedCode.a'))
if __name__=='__main__':
    name=sys.argv[1] if len(sys.argv)>1 else 'render'
    extra=['-DONWARD_TEST_LIBRARY=1'] if name=='control' else []
    subprocess.run(['clang++',*flags,*extra,'-fobjc-arc',here/(name+'.mm'),*link[start:],'-o',build/name],cwd=build,check=True)
