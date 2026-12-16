#!/usr/bin/env python3
"""Real packaged core -> loopback IMAP/SMTP. No relay credentials required."""
import json
import os
import queue
import socketserver
import subprocess
import sys
import tempfile
import threading
import time

mail = queue.Queue()
reject = threading.Event()
class SMTP(socketserver.StreamRequestHandler):
    def handle(self):
        def send(line): self.wfile.write(line.encode() + b'\r\n'); self.wfile.flush()
        send('220 localhost Parla test')
        while True:
            line = self.rfile.readline()
            if not line: return
            command = line.decode(errors='replace').strip().upper()
            if command.startswith(('EHLO', 'HELO')):
                send('250-localhost'); send('250-AUTH PLAIN LOGIN'); send('250 8BITMIME')
            elif command.startswith('AUTH PLAIN'):
                if len(command.split()) == 2: send('334 '); self.rfile.readline()
                send('235 Authentication successful')
            elif command.startswith('AUTH LOGIN'):
                send('334 VXNlcm5hbWU6'); self.rfile.readline()
                send('334 UGFzc3dvcmQ6'); self.rfile.readline(); send('235 Authentication successful')
            elif command == 'DATA':
                if reject.is_set(): send('451 Parla temporary SMTP failure'); continue
                send('354 End with dot')
                data = bytearray()
                while True:
                    line = self.rfile.readline()
                    if not line: return
                    if line == b'.\r\n': break
                    data.extend(line)
                mail.put(bytes(data)); send('250 Message accepted')
            elif command == 'QUIT': send('221 Bye'); return
            else: send('250 OK')
class IMAP(socketserver.StreamRequestHandler):
    def handle(self):
        def send(line): self.wfile.write(line.encode() + b'\r\n'); self.wfile.flush()
        send('* OK [CAPABILITY IMAP4rev1 AUTH=PLAIN IDLE] Parla loopback')
        while True:
            try: line = self.rfile.readline()
            except ConnectionResetError: return
            if not line: return
            parts = line.decode(errors='replace').strip().split(' ',2)
            if len(parts) < 2: continue
            tag, command = parts[:2]; command = command.upper()
            args = parts[2] if len(parts) > 2 else ''
            if command == 'CAPABILITY': send('* CAPABILITY IMAP4rev1 AUTH=PLAIN IDLE')
            elif command == 'AUTHENTICATE': send('+'); self.rfile.readline()
            elif command in ('SELECT','EXAMINE'):
                send('* FLAGS (\\Seen)'); send('* 0 EXISTS'); send('* OK [UIDVALIDITY 1] stable'); send('* OK [UIDNEXT 1] next')
            elif command in ('LIST','LSUB'): send(f'* {command} (\\HasNoChildren) "/" "INBOX"')
            elif command == 'STATUS': send('* STATUS "INBOX" (MESSAGES 0 UIDNEXT 1 UIDVALIDITY 1 UNSEEN 0)')
            elif command == 'UID' and args.upper().startswith('SEARCH'): send('* SEARCH')
            elif command == 'IDLE': send('+ idling'); self.rfile.readline()
            elif command == 'LOGOUT': send('* BYE'); send(tag + ' OK logout'); return
            elif command not in ('LOGIN','NOOP','CLOSE','UID','CREATE','SUBSCRIBE'):
                send(tag + ' BAD unsupported'); continue
            send(tag + ' OK completed')
class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

def main():
    with tempfile.TemporaryDirectory(prefix='parla-network-') as directory, Server(('127.0.0.1',0),SMTP) as smtp, Server(('127.0.0.1',0),IMAP) as imap:
        for listener in (smtp,imap): threading.Thread(target=listener.serve_forever,daemon=True).start()
        stderr = open(os.path.join(directory,'stderr.log'),'w+')
        core = subprocess.Popen([os.path.abspath(sys.argv[1])],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=stderr,text=True,
            env={**os.environ,'DC_ACCOUNTS_PATH':os.path.join(directory,'accounts')})
        replies = queue.Queue()
        def reader():
            for line in core.stdout: replies.put(json.loads(line))
        threading.Thread(target=reader,daemon=True).start()
        sequence = 0
        def call(method,*params):
            nonlocal sequence
            sequence += 1
            core.stdin.write(json.dumps(dict(jsonrpc='2.0',id=sequence,method=method,params=params))+'\n'); core.stdin.flush()
            reply = replies.get(timeout=40)
            assert reply['id'] == sequence and 'error' not in reply,(method,reply)
            return reply.get('result')
        try:
            account = call('add_account')
            transport = dict(addr='parla@example.invalid',password='loopback-only',
                imapServer='127.0.0.1',imapPort=imap.server_address[1],imapSecurity='plain',imapUser='parla',
                smtpServer='127.0.0.1',smtpPort=smtp.server_address[1],smtpSecurity='plain',smtpUser='parla')
            call('add_or_update_transport',account,transport)
            assert call('is_configured',account)
            call('start_io',account)
            other = call('add_account')
            call('add_or_update_transport',other,{**transport,'addr':'recipient@example.invalid'})
            card = call('make_vcard',other,[1])
            contact = call('import_vcard_contents',account,card)[0]
            assert call('lookup_contact_id_by_addr',account,'recipient@example.invalid') == contact
            chat = call('create_chat_by_contact_id',account,contact)
            for number in range(3):
                message = call('send_msg',account,chat,dict(text=f'Parla SMTP test {number}'))
                received = mail.get(timeout=30)
                assert b'message-id:' in received.lower()
                assert b'multipart/encrypted' in received.lower()
                deadline = time.monotonic()+20
                while call('get_message',account,message)['state'] < 26:
                    assert time.monotonic()<deadline, 'SMTP accepted but delivery state never advanced'
                    time.sleep(.05)
                assert message in call('get_message_ids',account,chat,False,False)
                assert 'Outgoing' in call('get_connectivity_html',account)
                call('stop_io',account); call('start_io',account)
            call('set_config',account,'force_encryption','0')
            email_contact = call('create_contact',account,'email@example.invalid','Email recipient')
            email_chat = call('create_chat_by_contact_id',account,email_contact)
            email_text = 'Parla unencrypted email test'
            call('send_msg',account,email_chat,dict(text=email_text))
            assert email_text.encode('ascii') in mail.get(timeout=30)
            call('set_config',account,'force_encryption','1')
            # A transient SMTP failure must stay queued, be visible in connectivity,
            # and recover on a network hint without resubmitting send_msg.
            reject.set()
            message = call('send_msg',account,chat,dict(text='Transient failure recovery'))
            deadline = time.monotonic()+20
            while 'Parla temporary SMTP failure' not in call('get_connectivity_html',account):
                assert time.monotonic()<deadline, 'SMTP failure missing from connectivity report'
                time.sleep(.05)
            assert call('get_message',account,message)['state'] < 26
            reject.clear(); call('maybe_network')
            mail.get(timeout=35)
            deadline = time.monotonic()+20
            while call('get_message',account,message)['state'] < 26:
                assert time.monotonic()<deadline, 'Queued message did not recover'
                time.sleep(.05)
            call('set_pinned_message_state',account,message,True)
            assert message in call('get_pinned_messages',account,chat)
            assert call('get_message',account,message)['isPinned']
            call('set_pinned_message_state',account,message,False)
            assert message not in call('get_pinned_messages',account,chat)
            notes = call('create_chat_by_contact_id',account,1)
            assert notes in call('get_chatlist_entries',account,10,None,None)
            call('forward_messages',account,[message],notes)
            forwarded = call('get_message_ids',account,notes,False,False)[-1]
            assert call('get_message',account,forwarded)['isForwarded']
            assert any(person['id'] == contact for person in call('get_contacts',account,0,None))
            group = call('create_group_chat',account,'Native group',False)
            call('add_contact_to_chat',account,group,contact)
            assert contact in call('get_chat_contacts',account,group)
            call('set_chat_name',account,group,'Renamed group')
            assert call('get_full_chat_by_id',account,group)['name'] == 'Renamed group'
            call('set_chat_ephemeral_timer',account,group,3600)
            assert call('get_chat_ephemeral_timer',account,group) == 3600
            call('remove_contact_from_chat',account,group,contact)
            assert contact not in call('get_chat_contacts',account,group)
            call('leave_group',account,group)
            assert not call('get_full_chat_by_id',account,group)['selfInGroup']
            call('delete_messages_for_all',account,[message])
            assert message not in call('get_message_ids',account,chat,False,False)
            assert forwarded in call('get_message_ids',account,notes,False,False)
            bundle = os.path.abspath(os.path.join(os.path.dirname(__file__),'../data/digues-poll-1.0.0.xdc'))
            poll = call('send_msg',account,chat,dict(file=bundle,viewtype='Webxdc'))
            info = call('get_webxdc_info',account,poll)
            assert info['sourceCodeUrl'] == 'https://digues.me/apps/poll' and info['isAppSender']
            payload = dict(v=1,t='create',q='Lunch?',opts=[dict(id='o1',text='Soup'),dict(id='o2',text='Rice')],
                anon=True,multi=False,quiz=False,creator=info['selfAddr'])
            call('send_webxdc_status_update',account,poll,json.dumps(dict(payload=payload,document='Lunch?',summary='0 votes')),'')
            assert json.loads(call('get_webxdc_status_updates',account,poll,0))[0]['payload'] == payload
            point = call('send_msg',account,chat,dict(text='Point of interest',location=[40.4,-3.7]))
            location = call('get_message',account,point)
            assert location['hasLocation']
            timestamp = location['timestamp']
            pins = call('get_locations',account,chat,1,timestamp-300,timestamp+300)
            assert any(row['msgId'] == point and row['latitude'] == 40.4 and row['longitude'] == -3.7 for row in pins)
            # Deleting an active scheduler must release it and leave other profiles usable.
            call('remove_account',account)
            call('select_account',other)
            assert [a['id'] for a in call('get_all_accounts')] == [other]
            call('set_config',other,'displayname','Still responsive')
            assert call('get_config',other,'displayname') == 'Still responsive'
            print('core network: encrypted and unencrypted SMTP, IMAP, retry, pins, '
                  'forwarding, groups, timers, polls and profile deletion OK')
        except BaseException:
            stderr.flush(); stderr.seek(0); print(stderr.read()[-12000:],file=sys.stderr); raise
        finally:
            core.stdin.close()
            try: core.wait(timeout=5)
            except subprocess.TimeoutExpired: core.kill(); core.wait()
            stderr.close()
            smtp.shutdown(); imap.shutdown()
if __name__ == '__main__': main()
