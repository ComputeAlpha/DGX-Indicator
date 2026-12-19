import json, collections, re, sys
d = json.load(open(sys.argv[1]))
v = d['violations']; u = d['unconnected_items']
print('errors', collections.Counter(x['type'] for x in v if x['severity'] == 'error'))
print('warnings', collections.Counter(x['type'] for x in v if x['severity'] == 'warning'))
print('unconnected', len(u))
c = collections.Counter()
for x in u:
    n = re.search(r'\[(.*?)\]', x['items'][0]['description']); nm = n.group(1) if n else '?'
    c[nm] += 1
print(dict(c))
for x in v:
    if x['severity'] == 'error':
        print(' E', x['type'], [(i['description'][:50], round(i['pos']['x'], 2), round(i['pos']['y'], 2)) for i in x['items']])
