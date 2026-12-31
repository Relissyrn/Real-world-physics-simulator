# Jinja2 and markupsafe, as Flask uses them.
from jinja2 import Environment, DictLoader, Template, select_autoescape, TemplateNotFound, UndefinedError, TemplateSyntaxError, StrictUndefined
from markupsafe import Markup, escape
def show(tt, **c):
    try: print(repr(Template(tt).render(**c)))
    except Exception as e: print(type(e).__name__, e)
class P:
    def __init__(self, n): self.name, self.tags = n, ["a", "b"]
    def hi(self, x="!"): return "hi " + self.name + x
show("Hello {{ name }}!", name="Pi"); show("{{ a + b * 2 - 1 }} {{ a / b }} {{ 7 // 2 }} {{ 7 % 4 }} {{ 2 ** 3 }} {{ -a }} {{ a ~ '/' ~ b }}", a=3, b=2)
show("{% if x > 3 and not y %}big{% elif x == 3 %}three{% else %}small{% endif %}", x=3, y=0); show("{% if a is defined %}y{% else %}n{% endif %} {{ q is undefined }} {{ 4 is even }} {{ 9 is divisibleby 3 }} {{ x is not none }}", a=1, x=2)
show("{% for p in all %}{{ loop.index }}/{{ loop.length }}:{{ p.name }}{{ ', ' if not loop.last }}{% else %}none{% endfor %}", all=[P("x"), P("y")]); show("{% for p in all %}{{ p }}{% else %}none{% endfor %}", all=[])
show("{% for k, v in d.items() %}{{ k }}={{ v }};{% endfor %} {{ d.a }} {{ d['b'] }} {{ d.zz }}|{{ d.keys()|list }}", d={"a": 1, "b": 2}); show("{% for i in range(6) if i is odd %}{{ i }}{{ loop.cycle('A', 'B') }}{% endfor %}")
show("{{ p.hi() }} {{ p.hi('?') }} {{ p.hi(x='#') }} {{ p.tags[1] }} {{ p.tags[0:1] }} {{ p.nothing }}|", p=P("n")); show("{{ zz.a }}"); show("{{ zz }}|{{ zz|default('none') }}|{{ ''|default('empty', true) }}")
show("{{ 'hello world'|title }} {{ 'ABC'|lower }} {{ [3,1,2]|sort|join('-') }} {{ [1,2,3]|sum }} {{ 3.14159|round(2) }} {{ 'x'|upper|center(5) }}| {{ '  t '|trim }} {{ 'abc'|length }} {{ [1,2]|first }} {{ [1,2]|last }} {{ 'a b c'|replace('b', 'X') }} {{ '42'|int + 1 }} {{ 'x'|int(7) }} {{ '1.5'|float }}")
show("{{ '%.1f C'|format(21.456) }} {{ \"%s-%d\" % ('a', 5) }} {{ [1,2,3,4]|select('even')|list }} {{ ps|map(attribute='name')|join(', ') }} {{ ps|selectattr('name', 'eq', 'x')|list|length }} {{ {'b': 1, 'a': 2}|dictsort }} {{ 'a long text that is cut here'|truncate(15) }} {{ 1500000|filesizeformat }}", ps=[P("x"), P("y")])
show("{% set a = 5 %}{% set b, c = 1, 2 %}{{ a + b + c }}{% for i in [1] %}{% set a = 9 %}{% endfor %}{{ a }}{% set n = namespace(v=0) %}{% for i in range(4) %}{% set n.v = n.v + i %}{% endfor %}{{ n.v }}{% set t %}<{{ a }}>{% endset %}{{ t }}")
show("a  {%- if true -%}  b  {%- endif %}  c\n{# note #}\n  d {{- 'e' }}\n"); show("line\n{% if true %}\nyes\n{% endif %}\nend\n"); show("{% raw %}{{ x }}{% endraw %} {{ '{{' }} {{ {'a': {'b': 3}}.a.b }}")
show("{% macro f(a, b='z') %}[{{ a }}{{ b }}{{ caller() if caller }}]{% endmacro %}{{ f(1) }}{{ f(1, b=2) }}{% call f(5) %}in{% endcall %}"); show("{% filter upper %}abc {{ x }}{% endfilter %}", x="d"); show("{% with a=1, b=2 %}{{ a + b }}{% endwith %}{{ a }}")
show("{{ 1 if false }}|{{ 'y' if x else 'n' }} {{ x and 'z' }} {{ 3 in [1,2,3] }} {{ 3 not in [1] }} {{ 1 < 2 < 3 }} {{ true }} {{ none }} {{ (1, 2) }} {{ [] }} {{ 'it''s' }}", x=1)
show("{% for i in x %}"); show("{{ a b }}"); show("{% foo %}"); show("{{ x|nofilter }}"); show("{{ 'a }}"); show("{% if x %}{% endfor %}"); show("{{ x }}", x=Markup("<b>")); show("{{ [1, 2, 3, 4, 5]|batch(2)|list }} {{ [{'g': 1, 'n': 'a'}, {'g': 2, 'n': 'b'}, {'g': 1, 'n': 'c'}]|groupby('g')|map(attribute='grouper')|list }}")
show("{% for r in t recursive %}<{{ r.n }}{{ loop(r.c) if r.c }}>{% endfor %}", t=[{"n": 1, "c": [{"n": 2, "c": []}, {"n": 3}]}, {"n": 4}])
env = Environment(loader=DictLoader({"base.html": "<title>{% block title %}Base{% endblock %}</title>{% block body %}none{% endblock %}|{{ foot }}|{{ self.title() }}", "page.html": "{% extends 'base.html' %}{% set foot = 'F' %}\nignored{% block title %}Page - {{ super() }}{% endblock %}{% block body %}{% include 'part.html' %}{% for x in xs %}<li>{{ x }}</li>{% endfor %}{% endblock %}",
    "part.html": "<p>{{ user }} & {{ html }}</p>", "m.html": "{% macro b(x) %}<b>{{ x }}</b>{% endmacro %}{% set v = 3 %}", "use.html": "{% from 'm.html' import b as bold, v %}{% import 'm.html' as m %}{{ bold('<i>') }}{{ m.b(2) }}{{ v }}", "t.txt": "{{ html }}"}), autoescape=select_autoescape())
print(env.get_template("page.html").render(user="<me>", html=Markup("<i>ok</i>"), xs=["a", "b&c", 3])); print(env.get_template("use.html").render()); print(env.get_template("t.txt").render(html="<a>"))
for n in ("no.html",):
    try: env.get_template(n)
    except TemplateNotFound as e: print(type(e).__name__, e, e.name)
env.filters["deg"] = lambda x: "%.1f°C" % x; env.globals["now"] = lambda: "noon"; env.trim_blocks = env.lstrip_blocks = True
print(repr(env.from_string("<ul>\n  {% for x in xs %}\n  <li>{{ x|deg }} {{ now() }}</li>\n  {% endfor %}\n</ul>\n{{ d|tojson }} {{ '<x>' }} {{ '<x>'|safe }} {{ {'a': '<'}|tojson }}").render(xs=[1, 2.55], d={"b": [1, None, True], "a": "x'y"})))
try: Environment(undefined=StrictUndefined).from_string("{{ x }}").render()
except UndefinedError as e: print(e)
m = Markup("<b>%s</b>") % "<x>"; print(m, m + "<y>", Markup("a").join(["<", ">"]), escape("\"'&"), m.striptags(), repr(m), Markup("{0} {k}").format("<", k=1), m.upper(), "<" + m, m.unescape())
