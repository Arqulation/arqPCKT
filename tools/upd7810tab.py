#!/usr/bin/env python3
# Makes src/gmaster/upd7810tab.inc, the uPD78C10/C11's opcode map (lengths, states, states when skipped, and
# which overlay flags each clears), from MAME's upd7810_table.cpp (BSD-3-Clause, Juergen Buchmueller): the
# table's facts, as NEC's manual gives them, recoded for our interpreter. Usage: upd7810tab.py table.cpp > inc
import re, sys

src = open(sys.argv[1]).read()
src = '\n'.join(l for l in src.split('\n') if not l.lstrip().startswith('//'))

ALU = ['ADD', 'ADC', 'ADDNC', 'SUB', 'SBB', 'SUBNB', 'ANA', 'ORA', 'XRA', 'GTA', 'LTA', 'NEA', 'EQA', 'ONA', 'OFFA']
IMM = {'ADI': 'ADD', 'ACI': 'ADC', 'ADINC': 'ADDNC', 'SUI': 'SUB', 'SBI': 'SBB', 'SUINB': 'SUBNB', 'ANI': 'ANA',
	'ORI': 'ORA', 'XRI': 'XRA', 'GTI': 'GTA', 'LTI': 'LTA', 'NEI': 'NEA', 'EQI': 'EQA', 'ONI': 'ONA', 'OFFI': 'OFFA'}
ALU16 = {'DADD': 'ADD', 'DADC': 'ADC', 'DADDNC': 'ADDNC', 'DSUB': 'SUB', 'DSBB': 'SBB', 'DSUBNB': 'SUBNB',
	'DAN': 'ANA', 'DOR': 'ORA', 'DXR': 'XRA', 'DGT': 'GTA', 'DLT': 'LTA', 'DNE': 'NEA', 'DEQ': 'EQA', 'DON': 'ONA',
	'DOFF': 'OFFA'}
R8 = ['V', 'A', 'B', 'C', 'D', 'E', 'H', 'L', 'EAH', 'EAL', 'PA', 'PB', 'PC', 'PD', 'PF', 'PT', 'MKH', 'MKL', 'ANM',
	'SMH', 'SML', 'EOM', 'ETMM', 'TMM', 'TM0', 'TM1', 'MA', 'MB', 'MCC', 'MC', 'MM', 'MF', 'MT', 'TXB', 'RXB', 'ZCM',
	'CR0', 'CR1', 'CR2', 'CR3']
XM = {'B': 'X_BC', 'D': 'X_DE', 'H': 'X_HL', 'Dp': 'X_DEP', 'Hp': 'X_HLP', 'Dm': 'X_DEM', 'Hm': 'X_HLM',
	'D_xx': 'X_DEI', 'H_A': 'X_HLA', 'H_B': 'X_HLB', 'H_EA': 'X_HLEA', 'H_xx': 'X_HLI', 'BC': 'X_BC', 'DE': 'X_DE',
	'HL': 'X_HL'}
R16 = {'BC': 'BC', 'DE': 'DE', 'HL': 'HL', 'EA': 'EA', 'VA': 'VA', 'SP': 'SP', 'S': 'SP', 'B': 'BC', 'D': 'DE',
	'H': 'HL', 'ECNT': 'ECNT', 'ECPT': 'ECPT', 'ETM0': 'ETM0', 'ETM1': 'ETM1'}

def o8(x):
	if x in R8: return 'O_' + x
	if x == 'w': return 'O_ABS'
	if x == 'wa': return 'O_WA'
	if x == 'xx': return 'O_IMM'
	raise ValueError(x)

def entry(name):
	p = name.split('_')
	f, rest = p[0], '_'.join(p[1:])
	k = lambda kind, alu='0', a='0', b='0': (kind, alu, a, b)
	if name in ('illegal', 'illegal2'): return k('K_ILL')
	if f == 'PRE': return k('K_PRE', a='T_' + rest)
	if f in ALU:
		if len(p) == 3: return k('K_ALU', 'A_' + f, o8(p[1]), o8(p[2]))
	if f[:-1] in ALU and f[-1] == 'X': return k('K_ALU', 'A_' + f[:-1], 'O_A', 'O_' + XM[rest])
	if f[:-1] in ALU and f[-1] == 'W': return k('K_ALU', 'A_' + f[:-1], 'O_A', 'O_WA')
	if f in IMM: return k('K_ALU', 'A_' + IMM[f], o8(p[1]), 'O_IMM')
	if f[:-1] in IMM and f[-1] == 'W': return k('K_ALU', 'A_' + IMM[f[:-1]], 'O_WA', 'O_IMM')
	if f in ALU16: return k('K_ALU16', 'A_' + ALU16[f], 'O_EA', 'O_' + p[2])
	if f in ('EADD', 'ESUB'): return k('K_ALU16', 'A_ADD' if f == 'EADD' else 'A_SUB', 'O_EA', 'O_' + p[2])
	if f == 'MOV':
		return k('K_MOV', a=o8(p[1]), b=o8(p[2]))
	if f == 'MVI':
		if p[1] == 'A': return k('K_MVIA')
		if p[1] == 'L': return k('K_MVIL')
		return k('K_MOV', a=o8(p[1]), b='O_IMM')
	if f == 'MVIW': return k('K_MOV', a='O_WA', b='O_IMM')
	if f == 'MVIX': return k('K_MOV', a='O_' + XM[p[1]], b='O_IMM')
	if f == 'LDAW': return k('K_MOV', a='O_A', b='O_WA')
	if f == 'STAW': return k('K_MOV', a='O_WA', b='O_A')
	if f == 'LDAX': return k('K_MOV', a='O_A', b='O_' + XM[rest])
	if f == 'STAX': return k('K_MOV', a='O_' + XM[rest], b='O_A')
	if f == 'LDEAX': return k('K_MOV16', a='W_EA', b='W_' + XM[rest])
	if f == 'STEAX': return k('K_MOV16', a='W_' + XM[rest], b='W_EA')
	if f == 'LXI':
		if p[1] == 'H': return k('K_LXIH')
		return k('K_MOV16', a='W_' + R16[p[1]], b='W_IMM')
	if f in ('LBCD', 'LDED', 'LHLD', 'LSPD'): return k('K_MOV16', a='W_' + R16[f[1:3]], b='W_ABS')
	if f in ('SBCD', 'SDED', 'SHLD', 'SSPD'): return k('K_MOV16', a='W_ABS', b='W_' + R16[f[1:3]])
	if f == 'DMOV': return k('K_MOV16', a='W_' + R16[p[1]], b='W_' + R16[p[2]])
	if f == 'INR': return k('K_INR', a=o8(p[1]))
	if f == 'DCR': return k('K_DCR', a=o8(p[1]))
	if f == 'INRW': return k('K_INR', a='O_WA')
	if f == 'DCRW': return k('K_DCR', a='O_WA')
	if f == 'INX': return k('K_INX', a='W_' + R16[p[1]])
	if f == 'DCX': return k('K_DCX', a='W_' + R16[p[1]])
	if f == 'PUSH': return k('K_PUSH', a='W_' + R16[p[1]])
	if f == 'POP': return k('K_POP', a='W_' + R16[p[1]])
	if f == 'BIT': return k('K_BIT', a=p[1])
	if f in ('SK', 'SKN'): return k('K_' + f, a='C_' + p[1])
	if f in ('SKIT', 'SKNIT'): return k('K_' + f, a='I_' + p[1])
	if f in ('SLL', 'SLR', 'SLLC', 'SLRC', 'RLL', 'RLR'): return k('K_' + f, a=o8(p[1]))
	if f in ('MUL', 'DIV'): return k('K_' + f, a=o8(p[1]))
	if f in ('DSLL', 'DSLR', 'DRLL', 'DRLR', 'RLD', 'RRD', 'DAA', 'NEGA', 'STC', 'CLC', 'EI', 'DI', 'HLT', 'STOP',
		'EXA', 'EXX', 'EXH', 'EXR', 'BLOCK', 'TABLE', 'JB', 'JR', 'JRE', 'JEA', 'CALB', 'CALF', 'CALT', 'RET',
		'RETS', 'RETI', 'SOFTI', 'NOP'):
		return k('K_' + f)
	if f in ('JMP', 'CALL'): return k('K_' + f)
	raise ValueError(name)

order = [('XX', 's_opXX_7810'), ('48', 's_op48'), ('4C', 's_op4C'), ('4D', 's_op4D'), ('60', 's_op60'),
	('64', 's_op64'), ('70', 's_op70'), ('74', 's_op74')]
print('// Made by tools/upd7810tab.py from MAME\'s upd7810_table.cpp (BSD-3-Clause, Juergen Buchmueller): the')
print('// opcode map of the uPD78C10/C11 as NEC gives it. Each entry: kind, ALU operation, operands, length,')
print('// states, states when skipped, the overlay flags (L0, L1) it clears.')
for short, t in order:
	i = src.index('upd7810_device::' + t + '[256]'); j = src.index('};', i)
	ents = re.findall(r'\{&upd7810_device::(\w+),\s*(\d+),\s*(\d+),\s*(\d+),\s*([\w| ]+)\}', src[i:j])
	assert len(ents) == 256, t
	print('static const struct UpdOp op%s[256] = {' % short)
	for n, (name, ln, cy, sk, mask) in enumerate(ents):
		kind, alu, a, b = entry(name)
		mask = mask.replace(' ', '')
		m = '0' if mask == '0' else mask.replace('L0', 'PSW_L0').replace('L1', 'PSW_L1')
		cy = int(cy) or (4 if kind == 'K_ILL' else 0)
		print('\t{ %s, %s, %s, %s, %s, %d, %s, %s }, // %02x %s' % (kind, alu, a, b, ln, cy, sk, m, n, name))
	print('};')
