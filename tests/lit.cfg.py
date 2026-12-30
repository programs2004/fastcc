from pathlib import Path

import lit.formats

config.name = 'fastcc'
config.suffixes = ['.c']
config.excludes = ['has_builtin.c', 'has_constexpr_builtin.c']
config.test_format = lit.formats.ShTest()
config.test_exec_root = Path(__file__).parent.parent / 'build' / 'test'
config.maxIndividualTestTime = 10
config.substitutions.append(('%cc', 'fcc'))
config.substitutions.append(('%cpp', 'fcc -E -P'))
