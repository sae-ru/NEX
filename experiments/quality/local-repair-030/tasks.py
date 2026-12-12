"""Fixed one-expression repairs. The model sees only the goal and original function."""
from itertools import product
from typing import NamedTuple

LANGS = ('NEX', 'Python', 'C++20')
SYSTEM = ('Repair only the final return expression. Output just the new expression on one line, '
          'without return, semicolon, Markdown or explanation. Use only the given variables, '
          'integer literals, parentheses, + - * %, comparisons and boolean operators. No calls.')


class Task(NamedTuple):
    name: str
    goal: str
    names: str
    bug: str
    reference: str  # for checking the harness before inference, never included in prompts
    cases: list
    result: str = 'bool'


small = [-3, -1, 0, 1, 2, 3]
pairs = list(product(small, repeat=2))
lists = [[1], [-5, 3], [0, 0, 9], [42, 1, -1]]
tasks = [
    Task('total', 'Return the precomputed total including the fee.', 'price fee',
         'totl', 'total', [((a, b), a+b) for a,b in pairs], 'i64'),
    Task('field', 'Return the value field of the given Item.', 'item',
         'item.valu', 'item.value', [((a,), a) for a in small], 'i64'),
    Task('append', 'Return the list with 42 appended to the end.', 'xs',
         'xs', 'updated', [((xs,), xs+[42]) for xs in lists+[[]]], 'list<i64>'),
    Task('replace', 'Return the nonempty list with only its first element changed to 42.', 'xs',
         'xs', 'updated', [((xs,), [42]+xs[1:]) for xs in lists], 'list<i64>'),
    Task('window', 'Accept timestamps in [start, end), including start and excluding end.', 'start end t',
         'start < t && t <= end', 'start <= t && t < end',
         [((a,b,t), a<=t<b) for a,b,t in product(small,repeat=3) if a<=b]),
    Task('overlap', 'Do the two closed intervals [a,b] and [c,d] share at least one point?', 'a b c d',
         'a < d && c < b', 'a <= d && c <= b',
         [((a,b,c,d), max(a,c)<=min(b,d)) for a,b,c,d in product([-1,0,1,2],repeat=4) if a<=b and c<=d]),
    Task('signs', 'True exactly when one input is negative and the other is strictly positive.', 'a b',
         'a * b <= 0', 'a * b < 0', [((a,b), a*b<0) for a,b in pairs]),
    Task('leap', 'Determine whether a positive year is a leap year in the Gregorian calendar.', 'year',
         'year % 4 == 0', 'year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)',
         [((y,), y%400==0 or (y%4==0 and y%100!=0)) for y in [1,4,100,400,1600,1700,1800,1900,1996,2000,2001,2024,2100,2400]]),
    Task('distance', 'Compute the squared Euclidean distance from (a,b) to (c,d).', 'a b c d',
         '(a - c) * (a - c) + (b + d) * (b + d)', '(a - c) * (a - c) + (b - d) * (b - d)',
         [((a,b,c,d), (a-c)**2+(b-d)**2) for a,b,c,d in product([-2,0,3],repeat=4)], 'i64'),
    Task('interior', 'Accept every integer from 0 through 10000 inclusive, without exceptions.', 'n',
         'n >= 0 && n <= 10000 && n != 5000', 'n >= 0 && n <= 10000',
         [((n,), 0<=n<=10000) for n in [-1,0,1,4999,5000,5001,9999,10000,10001]]),
]


def spelling(expr, lang):
    return expr.replace('&&','and').replace('||','or') if lang=='Python' else expr


def source(task, lang, expr):
    names = task.names.split()
    i = LANGS.index(lang)
    types = {'i64': ('i64','int','long long'), 'bool': ('bool','bool','bool'),
             'list<i64>': ('list<i64>','list[int]','std::vector<long long>')}
    ret = types[task.result][i]
    decl = ('struct Item { value: i64; }\n','class Item:\n    value: int\n',
            'struct Item { long long value; };\n')[i] if task.name=='field' else ''
    extra = {
        'total': ('let total = price + fee;', 'total = price + fee', 'auto total = price + fee;'),
        'append': ('let updated = push(xs, 42);', 'updated = xs + [42]', 'auto updated = xs; updated.push_back(42);'),
        'replace': ('let updated = set(xs, 0, 42);', 'updated = [42] + xs[1:]', 'auto updated = xs; updated[0] = 42;'),
    }.get(task.name, ('','',''))[i]
    t = 'Item' if task.name=='field' else ret if task.names=='xs' else types['i64'][i]
    params = ', '.join(t+' '+n if i==2 else n+': '+t for n in names)
    code = (f'fn f({params}) -> {ret} {{', f'def f({params}) -> {ret}:', f'{ret} f({params}) {{')[i]
    if extra:
        code += '\n    '+extra
    return decl+code+'\n    return '+expr+('' if i==1 else ';\n}')


def prompt(task, lang):
    return lang+'\n'+task.goal+'\n'+source(task,lang,spelling(task.bug,lang))


def checks(task, lang):
    i = LANGS.index(lang)
    lines = ['test fn oracle()->unit {', '', 'int main(){'][i]
    if task.name=='field' and i==1:
        lines += '\nitem = Item()'
    def literal(x):
        if type(x) is bool:
            return str(x) if i==1 else str(x).lower()
        if isinstance(x,list):
            return ('std::vector<long long>{'+','.join(map(str,x))+'}') if i==2 else str(x)
        return str(x)
    for args, expected in task.cases:
        values = ', '.join(map(literal,args))
        if task.name=='field':
            if i==1:
                lines += '\nitem.value = '+values
            values = ('Item('+values+')','item','Item{'+values+'}')[i]
        condition = 'f('+values+') == '+literal(expected)
        lines += '\n'+('assert('+condition+');','assert '+condition,'if (!('+condition+')) return 1;')[i]
    return lines+('' if i==1 else '\n}')+'\n'

